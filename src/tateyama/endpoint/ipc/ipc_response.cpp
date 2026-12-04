/*
 * Copyright 2018-2025 Project Tsurugi.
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
#include <exception>
#include <string>

#include <glog/logging.h>

#include <tateyama/logging.h>
#include <tateyama/proto/diagnostics.pb.h>

#include "ipc_response.h"
#include "tateyama/endpoint/common/endpoint_proto_utils.h"

namespace tateyama::endpoint::ipc {

// class server_wire
tateyama::status ipc_response::body(std::string_view body) {
    bool expected = false;
    if (complete_gate_.compare_exchange_strong(expected, true)) {
        VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " length = " << body.length() << " slot = " << index_;  //NOLINT
        if (data_channel_) {
            std::dynamic_pointer_cast<ipc_data_channel>(data_channel_)->shutdown(check_cancel());  // Guard against improper operation
            data_channel_.reset();
        }

        std::stringstream ss{};
        endpoint::common::header_content arg{};
        arg.session_id_ = session_id_;
        arg.blobs_ = &blobs_;
        if(auto res = endpoint::common::append_response_header(ss, body, arg, ::tateyama::proto::framework::response::Header::SERVICE_RESULT); ! res) {
            LOG_LP(ERROR) << "error formatting response message";
            return status::unknown;
        }
        auto s = ss.str();
        server_wire_.get_response_wire().write(s.data(), tateyama::common::wire::response_header(index_, s.length(), RESPONSE_BODY), worker_ != std::this_thread::get_id());
        set_completed();

        // The following API is used to reflect the fact that a response has been returned for a request in the
        // endpoint state transition. When the endpoint state reaches "zero requests without a returned response,"
        // there is a possibility that communication channels using shared memory will be released.
        //
        // Note that if the endpoint state is "not zero requests without a returned response," communication
        // channels using shared memory will not be released. Therefore, it is guaranteed that this shared memory
        // is not released before calling the following API.
        clean_up_();
        return tateyama::status::ok;
    }
    LOG_LP(ERROR) << "response is already completed";
    return status::unknown;        
}

tateyama::status ipc_response::body_head(std::string_view body_head) {
    if (check_cancel()) {
        LOG_LP(ERROR) << "request correspoinding to the response has been canceled";
        return status::unknown;
    }
    VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " slot = " << index_;  //NOLINT

    std::stringstream ss{};
    endpoint::common::header_content arg{};
    arg.session_id_ = session_id_;
    if(auto res = endpoint::common::append_response_header(ss, body_head, arg, ::tateyama::proto::framework::response::Header::SERVICE_RESULT); ! res) {
        LOG_LP(ERROR) << "error formatting response message";
        return status::unknown;
    }
    auto s = ss.str();
    server_wire_.get_response_wire().write(s.data(), tateyama::common::wire::response_header(index_, s.length(), RESPONSE_BODYHEAD), worker_ != std::this_thread::get_id());
    set_state(state::to_be_used);
    return tateyama::status::ok;
}

void ipc_response::error(proto::diagnostics::Record const& record) {
    bool expected = false;
    if (complete_gate_.compare_exchange_strong(expected, true)) {
        VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " slot = " << index_;  //NOLINT
        if (data_channel_) {
            // Guard against improper operation.
            // If the request has been canceled, mark the result set closed so that it is freed by the garbage collector.
            std::dynamic_pointer_cast<ipc_data_channel>(data_channel_)->shutdown(check_cancel());
            data_channel_.reset();
        }

        std::string s{};
        if(record.SerializeToString(&s)) {
            server_diagnostics(s);
        } else {
            LOG_LP(ERROR) << "error formatting diagnostics message";
            server_diagnostics("");
        }
        set_completed();

        // see the comment added to body()
        clean_up_();
    } else {
        LOG_LP(ERROR) << "response is already completed";
    }
}

void ipc_response::server_diagnostics(std::string_view diagnostic_record) {
    std::stringstream ss{};
    endpoint::common::header_content arg{};
    arg.session_id_ = session_id_;
    if(! endpoint::common::append_response_header(ss, diagnostic_record, arg, tateyama::proto::framework::response::Header::SERVER_DIAGNOSTICS)) {
        LOG_LP(ERROR) << "error formatting response message";
        return;
    }
    auto s = ss.str();
    server_wire_.get_response_wire().write(s.data(), tateyama::common::wire::response_header(index_, s.length(), RESPONSE_BODY), worker_ != std::this_thread::get_id());
}

tateyama::status ipc_response::acquire_channel(std::string_view name, std::shared_ptr<tateyama::api::server::data_channel>& ch, std::size_t max_writer_count) {
    if (complete_gate_.load()) {
        LOG_LP(ERROR) << "response is already completed";
        set_state(state::acquire_failed);
        return tateyama::status::unknown;
    }
    if (max_writer_count > (UINT8_MAX + 1)) {
        LOG_LP(ERROR) << "too large writer count (" << max_writer_count << ") given";
        set_state(state::acquire_failed);
        return tateyama::status::unknown;
    }
    try {
        data_channel_ = std::make_shared<ipc_data_channel>(server_wire_.create_resultset_wires(name, max_writer_count), garbage_collector_);
    } catch (std::exception &ex) {
        ch = nullptr;

        LOG_LP(INFO) << "Running out of shared memory for result set transfers. Probably due to too many result sets being opened";
        set_state(state::acquire_failed);
        return tateyama::status::unknown;
    }
    VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " data_channel_ = " << static_cast<const void*>(data_channel_.get());  //NOLINT

    if (ch = data_channel_; ch != nullptr) {
        set_state(state::acquired);
        return tateyama::status::ok;
    }
    LOG_LP(ERROR) << "cannot aquire a channel for unknown reason";
    set_state(state::acquire_failed);
    return tateyama::status::unknown;
}

tateyama::status ipc_response::release_channel(tateyama::api::server::data_channel& ch) {
    VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " data_channel_ = " << static_cast<const void*>(data_channel_.get());  //NOLINT

    if (data_channel_.get() == &ch) {
        std::dynamic_pointer_cast<ipc_data_channel>(data_channel_)->shutdown(check_cancel());
        data_channel_ = nullptr;
        set_state(state::released);
        return tateyama::status::ok;
    }
    LOG_LP(ERROR) << "the parameter given (tateyama::api::server::data_channel& ch) does not match the data_channel_ this object has";
    set_state(state::release_failed);
    return tateyama::status::unknown;
}

// class ipc_data_channel
tateyama::status ipc_data_channel::acquire(std::shared_ptr<tateyama::api::server::writer>& wrt) {
    try {
        auto ipc_wrt = std::make_shared<ipc_writer>(resultset_wires_->acquire());
        wrt = std::dynamic_pointer_cast<tateyama::api::server::writer>(ipc_wrt);
        VLOG_LP(log_trace) << " data_channel_ = " << static_cast<const void*>(this) << " writer = " << static_cast<const void*>(wrt.get());  //NOLINT
        {
            std::unique_lock lock{mutex_};
            data_writers_.emplace(std::move(ipc_wrt));
        }
        return tateyama::status::ok;
    } catch(const std::runtime_error& ex) {
        wrt = nullptr;

        LOG_LP(INFO) << ex.what();
        return tateyama::status::unknown;
    } catch(const std::out_of_range& ex) {
        wrt = nullptr;

        LOG_LP(INFO) << "attempted to acquire more than the declared number of writers";
        return tateyama::status::unknown;
    } catch (const std::exception &ex) {
        wrt = nullptr;

        LOG_LP(ERROR) << "unknown error ipc_data_channel::acquire: " << ex.what();
        return tateyama::status::unknown;
    }
}

tateyama::status ipc_data_channel::release(tateyama::api::server::writer& wrt) {
    VLOG_LP(log_trace) << " data_channel_ = " << static_cast<const void*>(this) << " writer = " << static_cast<const void*>(&wrt);  //NOLINT
    {
        std::unique_lock lock{mutex_};
        if (auto itr = data_writers_.find(dynamic_cast<ipc_writer*>(&wrt)); itr != data_writers_.end()) {
            (*itr)->release();
            data_writers_.erase(itr);
            return tateyama::status::ok;
        }
    }
    LOG_LP(ERROR) << "cannot find the writer to be released";
    return tateyama::status::unknown;
}

void ipc_data_channel::shutdown(bool force_close) {
    std::unique_lock lock{mutex_};

    if (resultset_wires_) {
        if (force_close) {
            resultset_wires_->force_close();
        }
        resultset_wires_->set_eor();
        for (auto&& it = data_writers_.begin(), last = data_writers_.end(); it != last;) {
            (*it)->release();
            it = data_writers_.erase(it);
        }
        // always hand over to the garbage collector, even if the client has already closed the result set,
        // since writer threads may still be using the buffer; it is freed once the writers become disposable.
        garbage_collector_.put(std::move(resultset_wires_));
    }
}

// class writer
tateyama::status ipc_writer::write(char const* data, std::size_t length) {
    VLOG_LP(log_trace) << static_cast<const void*>(this);  //NOLINT
    if (released_.load()) {
        LOG_LP(INFO) << "ipc_writer (" << static_cast<const void*>(this) << ") has already been released";  //NOLINT
        return tateyama::status::unknown;
    }

    try {
        resultset_wire_->write(data, length);
        return tateyama::status::ok;
    } catch (std::exception &ex) {
        LOG_LP(ERROR) << ex.what();
    }
    return tateyama::status::unknown;
}

tateyama::status ipc_writer::commit() {
    VLOG_LP(log_trace) << static_cast<const void*>(this);  //NOLINT
    if (released_.load()) {
        LOG_LP(INFO) << "ipc_writer (" << static_cast<const void*>(this) << ") has already been released";  //NOLINT
        return tateyama::status::unknown;
    }

    resultset_wire_->flush();
    return tateyama::status::ok;
}

void ipc_writer::release() {
    released_.store(true);
    resultset_wire_->release(std::move(resultset_wire_));
}

}

namespace tateyama::endpoint::ipc {

ipc_writer::ipc_writer(server_wire_container::unq_p_resultset_wire_conteiner wire)
    : resultset_wire_(std::move(wire)) {}

ipc_data_channel::ipc_data_channel(server_wire_container::unq_p_resultset_wires_conteiner resultset_wires, garbage_collector& gc)
    : resultset_wires_(std::move(resultset_wires)), garbage_collector_(gc) {
}

ipc_data_channel::~ipc_data_channel() {
    shutdown(false);
}

ipc_response::ipc_response(server_wire_container& server_wire,
             std::size_t index,
             std::function<void(void)> clean_up,
             const tateyama::endpoint::common::configuration& conf,
             std::thread::id worker)
  :
      tateyama::endpoint::common::response(index, conf),
      server_wire_(server_wire),
      garbage_collector_(*server_wire_.get_garbage_collector()),
      clean_up_(std::move(clean_up)),
      worker_(worker) {
  }

ipc_response::~ipc_response() {
    data_channel_.reset();
}

}  // namespace tateyama::endpoint::ipc
