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

#include <future>
#include <thread>
#include <chrono>

#include "tateyama/endpoint/common/worker_common.h"

#include "tateyama/endpoint/stream/stream.h"

namespace tateyama::endpoint::stream::bootstrap {

class alignas(64) stream_worker : public tateyama::endpoint::common::worker_common {
 public:
    /**
     * @brief Construct a new object.
     * @param service the routing service
     * @param conf the endpoint configuration
     * @param session_id the session id
     * @param stream the stream_socket of the session
     * @param decline true if this worker declines the session because the number of sessions exceeds the limit
     */
    stream_worker(tateyama::framework::routing_service& service,
                  const tateyama::endpoint::common::configuration& conf,
                  std::size_t session_id,
                  std::unique_ptr<stream_socket> stream,
                  bool decline);

    /**
     * @brief Process the session until it ends.
     * @details Performs the handshake first (or, in the decline case, answers the handshake with an error
     * and returns), then receives requests and dispatches them to the services until the session is
     * shut down or the socket is closed. The socket is left open when the session has been established,
     * and is closed by delete_hook().
     */
    void run();

    /**
     * @brief Request shutdown of the session.
     * @param type the shutdown request type
     * @return true if the shutdown request state has been changed, false otherwise
     */
    bool terminate(tateyama::session::shutdown_request_type type) {
        VLOG_LP(log_trace) << "send terminate request: session_id = " << std::to_string(session_id());

        return request_shutdown(type);
    }

    /**
     * @brief Complete the shutdown of this worker and close the socket.
     * @details Called after run() returns and the worker has been removed from the live workers.
     * Sends the response to the shutdown request from the client, if any, and waits for the session bye
     * of the client before closing the socket.
     */
    void delete_hook();

private:
    tateyama::framework::routing_service& service_;
    std::unique_ptr<stream_socket> session_stream_;
    const tateyama::endpoint::common::configuration& conf_;
    const bool decline_;
    static constexpr std::chrono::duration poll_interval = std::chrono::milliseconds(20);

    void notify_of_decline(tateyama::proto::endpoint::request::Request& rq, tateyama::api::server::response* response);
    void wait_for_disconnection();

    void resultset_force_close() override {}
    bool has_incomplete_resultset() override {
        return false;
    }
};

}
