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
#pragma once

#include <atomic>
#include <future>
#include <thread>
#include <memory>
#include <functional>
#include <map>
#include <utility>
#include <vector>
#include <mutex>
#include <chrono>
#include <string>

#include <tateyama/status.h>
#include <tateyama/framework/routing_service.h>
#include <tateyama/framework/component_ids.h>
#include <tateyama/status/resource/bridge.h>
#include <tateyama/logging_helper.h>
#include <tateyama/session/resource/bridge.h>
#include <tateyama/session/variable_set.h>
#include <tateyama/api/server/session_store.h>

#include <tateyama/proto/endpoint/request.pb.h>
#include <tateyama/proto/endpoint/response.pb.h>
#include <tateyama/proto/core/request.pb.h>
#include <tateyama/proto/core/response.pb.h>
#include <tateyama/proto/diagnostics.pb.h>

#include "request.h"
#include "response.h"
#include "listener_common.h"
#include "worker_configuration.h"
#include "alive_timer.h"

namespace tateyama::endpoint::common {

class worker_common {
public:
    /**
     * @brief create a new object
     * @details sets up the session resources and session context, registers the session context to the session
     * resource (if available), and initializes the expiration time.
     * @param config the worker configuration
     * @param session_id the session id
     * @param conn_info the connection information
     */
    worker_common(const configuration& config, std::size_t session_id, std::string_view conn_info);
    /**
     * @brief destruct the object, joining the worker thread if it is joinable
     * @details logs the end of the session if the user has been authenticated.
     */
    virtual ~worker_common();

    /**
     * @brief Copy and move constructers are delete.
     */
    worker_common(worker_common const&) = delete;
    worker_common(worker_common&&) = delete;
    worker_common& operator = (worker_common const&) = delete;
    worker_common& operator = (worker_common&&) = delete;

    /**
     * @brief run the given function in a new worker thread
     * @param func the function to run
     */
    void invoke(std::function<void(void)> func) {
        task_ = std::packaged_task<void()>(std::move(func));
        future_ = task_.get_future();
        thread_ = std::thread(std::move(task_));
    }

    /**
     * @brief returns whether the function started by invoke() has finished
     * @return true if the worker thread has finished
     */
    [[nodiscard]] bool is_terminated() const;

    /**
     * @brief returns whether the worker has no ongoing work
     * @return true if all requests (responses and result sets) are completed and the worker thread has finished
     */
    [[nodiscard]] bool is_quiet();

    /**
     * @brief Register this in the session_context.
     * @param me the shared_ptr of this object
     */
    void register_worker_in_context(const std::shared_ptr<worker_common>& me);

    /**
     * @brief dispose the session_elements in the session_store.
     */
    void dispose_session_store();

    /**
     * @brief print diagnostics
     */
    void print_diagnostic(std::ostream& os);

    /**
     * @brief apply callback function to ongoing request
     * @param func the callback function
     */
    void foreach_request(const listener_common::callback& func);
    /**
     * @brief returns session id
     */
    [[nodiscard]] std::size_t session_id() const noexcept {
        return resources_.session_id();
    }

protected:
    const connection_type connection_type_; // NOLINT

    // for ipc endpoint only
    std::string connection_info_{};         // NOLINT
    // for stream endpoint only
    std::size_t max_result_sets_{};         // NOLINT

    // for future
    std::packaged_task<void()> task_;       // NOLINT
    std::future<void> future_;              // NOLINT
    std::thread thread_{};                  // NOLINT

    // for session management
    const std::shared_ptr<tateyama::session::resource::bridge> session_;  // NOLINT

    // local_id
    std::size_t local_id_{};  // NOLINT

    bool handshake(tateyama::api::server::request* req, tateyama::api::server::response* res);

    static void handshake_error(tateyama::api::server::response* res,
                       tateyama::proto::diagnostics::Code code,
                       const std::string& message);

    class psudo_exception_of_continue : public std::exception {
        // no special member
    };

    static void notify_client(tateyama::api::server::response* res,
                       tateyama::proto::diagnostics::Code code,
                       const std::string& message);

    bool endpoint_service(const std::shared_ptr<tateyama::api::server::request>& req,    //NOLINT(readability-function-cognitive-complexity)
                          const std::shared_ptr<tateyama::api::server::response>& res,
                          std::size_t slot);

    bool routing_service_chain(const std::shared_ptr<tateyama::api::server::request>& req,
                               const std::shared_ptr<tateyama::api::server::response>& res,
                               std::size_t index);

    [[nodiscard]] bool shutdown_from_client() const noexcept {
        return complete_shutdown_from_client_;
    }

    void shutdown_complete();

    [[nodiscard]] bool register_reqres(std::size_t slot, const std::shared_ptr<tateyama::endpoint::common::request>& request, const std::shared_ptr<tateyama::endpoint::common::response>& response) noexcept;

    void remove_reqres(std::size_t slot) noexcept;

    /**
     * @brief returns whether a shutdown has been requested, without side effects unlike check_shutdown_request()
     */

    [[nodiscard]] bool is_shutdown_requested() const {
        auto sr = session_context_->shutdown_request();
        return (sr == tateyama::session::shutdown_request_type::graceful) ||
            (sr == tateyama::session::shutdown_request_type::forceful);
    }

    bool check_shutdown_request();

    void care_reqreses();

    bool is_completed();

    void foreach_reqreses(const std::function<void(tateyama::endpoint::common::response&)>& func);

    bool request_shutdown(tateyama::session::shutdown_request_type type) noexcept;

    [[nodiscard]] bool has_incomplete_response();

    virtual void resultset_force_close() = 0;
    virtual bool has_incomplete_resultset() = 0;

    void update_expiration_time(bool force = false);
    bool is_expiration_time_over();
    tateyama::endpoint::common::resources& resources() {
        return resources_;
    }

private:
    constexpr static std::uint64_t ENDPOINT_BROKER_SERVICE_MESSAGE_VERSION_MAJOR = 0;
    constexpr static std::uint64_t ENDPOINT_BROKER_SERVICE_MESSAGE_VERSION_MINOR = 2;

    const configuration& config_;
    tateyama::endpoint::common::resources resources_;
    const std::shared_ptr<tateyama::session::resource::session_context_impl> session_context_;
    bool enable_timeout_;
    std::chrono::seconds refresh_timeout_;
    std::chrono::seconds max_refresh_timeout_;
    authentication::resource::bridge* auth_;
    alive_timer authentication_timer_;
    std::map<std::size_t, std::pair<std::shared_ptr<tateyama::endpoint::common::request>, std::shared_ptr<tateyama::endpoint::common::response>>> reqreses_{};
    std::mutex mtx_reqreses_{};
    std::map<std::size_t, std::shared_ptr<tateyama::api::server::response>> shutdown_response_{};
    bool cancel_requested_to_all_responses_{};
    bool dispose_done_{};
    bool complete_shutdown_from_client_{};
    std::atomic_bool shutdown_completed_{};

    bool is_all_request_completed();
    void dump_message(std::ostream& os, std::string_view message) {
        for (auto&& c: message) {
            os << std::hex << std::setw(2) << std::setfill('0') << (static_cast<std::uint32_t>(c) & 0xffU) << " ";
        }
    }
};

}  // tateyama::endpoint::common
