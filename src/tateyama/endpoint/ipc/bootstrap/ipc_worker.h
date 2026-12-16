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

#include "tateyama/endpoint/common/worker_common.h"
#include "tateyama/endpoint/ipc/ipc_request.h"
#include "tateyama/endpoint/ipc/ipc_response.h"

#include "server_wires_impl.h"

namespace tateyama::endpoint::ipc::bootstrap {

class alignas(64) ipc_worker : public tateyama::endpoint::common::worker_common {
public:
    /**
     * @brief Create a worker object that serves an IPC session.
     * @param service the routing service to which requests are passed
     * @param conf the endpoint configuration
     * @param session_id the session id
     * @param wire the server wire container of the session
     */
    ipc_worker(tateyama::framework::routing_service& service,
               const tateyama::endpoint::common::configuration& conf,
               std::size_t session_id,
               std::unique_ptr<server_wire_container_impl> wire);

    /**
     * @brief Mark the shutdown of this worker completed and notify the response wire of the shutdown.
     */
    void delete_hook() {
        shutdown_complete();
        wire_->get_response_wire().notify_shutdown();
    }

    /**
     * @brief Process the requests of the session until the session ends.
     * @details Performs the handshake first, then receives requests and passes them to the endpoint
     * broker or the routing service. Returns when a disconnection or a shutdown is requested and completed,
     * or when an error occurs.
     */
    void run();

    /**
     * @brief Request shutdown of the session from outside the communication partner.
     * @details Also wakes up the worker waiting for a request.
     * @param type the type of the shutdown request
     * @return the result of request_shutdown() of worker_common
     */
    bool terminate(tateyama::session::shutdown_request_type type);

private:
    tateyama::framework::routing_service& service_;
    std::unique_ptr<server_wire_container_impl> wire_;
    server_wire_container_impl::wire_container_impl* request_wire_container_;
    const tateyama::endpoint::common::configuration& conf_;

    bool notify_expiration_time_over_{};

    void resultset_force_close() override {
        wire_->get_garbage_collector()->force_close();
    }

    bool has_incomplete_resultset() override {
        auto* gc = wire_->get_garbage_collector();
        gc->dump();
        return !gc->empty();
    }

    bool handle_peep_exception();
    void on_response_completed(std::size_t index);
};

}
