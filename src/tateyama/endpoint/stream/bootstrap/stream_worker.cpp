/*
 * Copyright 2018-2026 Project Tsurugi.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include <chrono>

#include "stream_worker.h"

#ifdef ENABLE_ALTIMETER
#include "tateyama/endpoint/altimeter/logger.h"
#endif
#include "tateyama/endpoint/stream/stream_request.h"
#include "tateyama/endpoint/stream/stream_response.h"

namespace tateyama::endpoint::stream::bootstrap {

void stream_worker::run()  // NOLINT(readability-function-cognitive-complexity)
{
    while (true) {
        pthread_setname_np(pthread_self(), "tcp_worker");
        std::uint16_t slot{};
        std::string payload{};
        switch (session_stream_->await(slot, payload)) {

        case tateyama::endpoint::stream::stream_socket::await_result::payload:
        {
            stream_request request_obj{*session_stream_, payload,  resources(), local_id_++, conf_};
            stream_response response_obj{*session_stream_, slot, [](){}, conf_};

            if (decline_) {
                auto request = request_obj.payload();
                tateyama::proto::endpoint::request::Request rq{};
                if(!rq.ParseFromArray(request.data(), static_cast<int>(request.size()))) {
                    std::string error_message{"request parse error"};
                    LOG_LP(INFO) << error_message;
                    notify_client(&response_obj, tateyama::proto::diagnostics::Code::INVALID_REQUEST, error_message);
                    return;
                }
                notify_of_decline(rq, &response_obj);
                if (session_stream_->await(slot, payload) == tateyama::endpoint::stream::stream_socket::await_result::payload) {
                    LOG_LP(INFO) << "illegal procedure (receive a request in spite of a decline case)";  // should not reach here
                } else {
                    VLOG_LP(log_trace) << "session termination due to reaching the maximum number of sessions: session_id = " << std::to_string(session_id());
                }
                session_stream_->close();
                return;
            }

            try {
                if (! handshake(static_cast<tateyama::api::server::request*>(&request_obj), static_cast<tateyama::api::server::response *>(&response_obj))) {
                    if (session_stream_->await(slot, payload) == tateyama::endpoint::stream::stream_socket::await_result::payload) {
                        LOG_LP(INFO) << "illegal termination of the session due to handshake error";  // should not reach here
                    }
                    session_stream_->close();
                    return;
                }
            } catch (psudo_exception_of_continue &ex) {
                continue;
            }

            session_stream_->change_slot_size(max_result_sets_);
            break;
        }

        case tateyama::endpoint::stream::stream_socket::await_result::timeout:
            continue;

        case tateyama::endpoint::stream::stream_socket::await_result::socket_closed:
            session_stream_->close();
            VLOG_LP(log_trace) << "socket has been closed by the client: session_id = " << std::to_string(session_id());
            return;

        case tateyama::endpoint::stream::stream_socket::await_result::termination_request:
            VLOG_LP(log_trace) << "received shutdown request: session_id = " << std::to_string(session_id());
            if (shutdown_from_client()) {
                session_stream_->send_session_bye_ok();
            }
            return;

        default:
            session_stream_->close();
            VLOG_LP(log_trace) << "detects illegal state: session_id = " << std::to_string(session_id());
            return;
        }
        break;
    }

    VLOG(log_debug_timing_event) << "/:tateyama:timing:session:started " << std::to_string(session_id());
#ifdef ENABLE_ALTIMETER
    const std::chrono::time_point session_start_time = std::chrono::high_resolution_clock::now();
    tateyama::endpoint::altimeter::session_start(conf_.database_info(), resources().session_info());
#endif
    bool notiry_expiration_time_over{};
    while(true) {
        std::uint16_t slot{};
        std::string payload{};

        switch (session_stream_->await(slot, payload)) {
        case tateyama::endpoint::stream::stream_socket::await_result::payload:
        {
            update_expiration_time();
            auto request = std::make_shared<stream_request>(*session_stream_, payload,  resources(), local_id_++, conf_);
            switch (request->service_id()) {
            case tateyama::framework::service_id_endpoint_broker:
            {
                auto response = std::make_shared<stream_response>(*session_stream_, slot, [](){}, conf_);
                // currently cancel request only
                if (endpoint_service(std::dynamic_pointer_cast<tateyama::api::server::request>(request),
                                     std::dynamic_pointer_cast<tateyama::endpoint::common::response>(response),
                                     slot)) {
                    continue;
                }
                VLOG_LP(log_info) << "terminate worker because endpoint service returns an error";
                break;
            }
            case tateyama::framework::service_id_routing:
            {
                auto response = std::make_shared<stream_response>(*session_stream_, slot, [this, slot](){remove_reqres(slot);}, conf_);
                if (!register_reqres(slot,
                                     std::dynamic_pointer_cast<tateyama::endpoint::common::request>(request),
                                     std::dynamic_pointer_cast<tateyama::endpoint::common::response>(response))) {
                    continue;  // error has been notified to the client
                }
                if (routing_service_chain(std::dynamic_pointer_cast<tateyama::api::server::request>(request),
                                          std::dynamic_pointer_cast<tateyama::api::server::response>(response),
                                          slot)) {
                    care_reqreses();
                    if (check_shutdown_request() && is_completed()) {
                        VLOG_LP(log_trace) << "received and completed shutdown request: session_id = " << std::to_string(session_id());
                        break;  // the response to the shutdown request is sent by delete_hook()
                    }
                    continue;
                }
                if (service_(std::dynamic_pointer_cast<tateyama::api::server::request>(request),
                             std::dynamic_pointer_cast<tateyama::api::server::response>(response))) {
                    continue;
                }
                VLOG_LP(log_info) << "terminate worker because service returns an error";
                break;
            }
            default:
            {
                auto response = std::make_shared<stream_response>(*session_stream_, slot, [this, slot](){remove_reqres(slot);}, conf_);
                if (!check_shutdown_request()) {
                    if (!register_reqres(slot,
                                         std::dynamic_pointer_cast<tateyama::endpoint::common::request>(request),
                                         std::dynamic_pointer_cast<tateyama::endpoint::common::response>(response))) {
                        continue;  // error has been notified to the client
                    }
                    if(service_(std::dynamic_pointer_cast<tateyama::api::server::request>(request),
                                std::dynamic_pointer_cast<tateyama::api::server::response>(response))) {
                        continue;
                    }
                    VLOG_LP(log_info) << "terminate worker because service returns an error";
                } else {
                    notify_client(response.get(), tateyama::proto::diagnostics::SESSION_CLOSED, "this session is already shutdown");
                    continue;
                }
            }
            }
            request = nullptr;
            break;
        }

        case tateyama::endpoint::stream::stream_socket::await_result::timeout:
            care_reqreses();
            if (check_shutdown_request() && is_completed()) {
                VLOG_LP(log_trace) << "received and completed shutdown request: session_id = " << std::to_string(session_id());
                break;  // the response to the shutdown request, if any, is sent by delete_hook()
            }
            if (!notiry_expiration_time_over) {
                if (is_expiration_time_over()) {
                    request_shutdown(tateyama::session::shutdown_request_type::forceful);
                    notiry_expiration_time_over = true;
                }
            }
            continue;

        case tateyama::endpoint::stream::stream_socket::await_result::termination_request:
            request_shutdown(tateyama::session::shutdown_request_type::forceful);
            session_stream_->send_session_bye_ok();
            continue;

        case tateyama::endpoint::stream::stream_socket::await_result::socket_closed:
            VLOG_LP(log_trace) << "socket has been closed by the client: session_id = " << std::to_string(session_id());
            while (!is_completed()) {
                care_reqreses();
                std::this_thread::sleep_for(poll_interval);
            }
            break;

        default:  // some error
            VLOG_LP(log_trace) << "detects illegal state: session_id = " << std::to_string(session_id());
            break;
        }
        break;
    }

#ifdef ENABLE_ALTIMETER
    tateyama::endpoint::altimeter::session_end(conf_.database_info(), resources().session_info(), std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - session_start_time).count());
#endif
    VLOG(log_debug_timing_event) << "/:tateyama:timing:session:finished " << session_id();
}

void stream_worker::delete_hook() {
    shutdown_complete();
    if (shutdown_from_client()) {
        wait_for_disconnection();
    }
    session_stream_->close();
}

void stream_worker::wait_for_disconnection() {
    while (true) {
        std::uint16_t slot{};
        std::string payload{};
        switch (session_stream_->await(slot, payload)) {
        case tateyama::endpoint::stream::stream_socket::await_result::payload:
        {
            stream_response response_obj{*session_stream_, slot, [](){}, conf_};
            notify_client(&response_obj, tateyama::proto::diagnostics::SESSION_CLOSED, "this session is already shutdown");
            continue;
        }
        case tateyama::endpoint::stream::stream_socket::await_result::timeout:
            continue;
        case tateyama::endpoint::stream::stream_socket::await_result::termination_request:
            VLOG_LP(log_trace) << "received session bye after shutdown: session_id = " << std::to_string(session_id());
            session_stream_->send_session_bye_ok();
            return;
        case tateyama::endpoint::stream::stream_socket::await_result::socket_closed:
            VLOG_LP(log_trace) << "socket has been closed by the client after shutdown: session_id = " << std::to_string(session_id());
            return;
        default:
            VLOG_LP(log_trace) << "detects illegal state after shutdown: session_id = " << std::to_string(session_id());
            return;
        }
    }
}

stream_worker::stream_worker(tateyama::framework::routing_service& service,
              const tateyama::endpoint::common::configuration& conf,
              std::size_t session_id,
              std::unique_ptr<stream_socket> stream,
              const bool decline)
    : worker_common(conf, session_id, stream->connection_info()),
      service_(service),
      session_stream_(std::move(stream)),
      conf_(conf),
      decline_(decline) {
}

void stream_worker::notify_of_decline(tateyama::proto::endpoint::request::Request& rq, tateyama::api::server::response* response) {
    switch (rq.command_case()) {
    case tateyama::proto::endpoint::request::Request::kEncryptionKey:
    {
        tateyama::proto::endpoint::response::EncryptionKey rp{};
        auto re = rp.mutable_error();
        re->set_message("requests for session connections exceeded the maximum number of sessions");
        re->set_code(tateyama::proto::diagnostics::Code::RESOURCE_LIMIT_REACHED);
        response->body(rp.SerializeAsString());
        rp.clear_error();
        return;
    }
    case tateyama::proto::endpoint::request::Request::kHandshake:
    {
        tateyama::proto::endpoint::response::Handshake rp{};
        auto re = rp.mutable_error();
        re->set_message("requests for session connections exceeded the maximum number of sessions");
        re->set_code(tateyama::proto::diagnostics::Code::RESOURCE_LIMIT_REACHED);
        response->body(rp.SerializeAsString());
        rp.clear_error();
        return;
    }
    default:
        notify_client(response, tateyama::proto::diagnostics::Code::INVALID_REQUEST, "invalid request for handshake phase");
    }
}

}  // namespace tateyama::endpoint::stream::bootstrap
