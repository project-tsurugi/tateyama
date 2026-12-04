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
#pragma once

#include <memory>
#include <vector>
#include <set>
#include <string>
#include <exception>
#include <thread>
#include <chrono>
#include <mutex>
#include <csignal>

#include <boost/thread/barrier.hpp>

#include <gflags/gflags.h>
#include <glog/logging.h>

#include <tateyama/logging.h>
#include <tateyama/utils/boolalpha.h>

#include "tateyama/endpoint/common/listener_common.h"
#include "tateyama/endpoint/common/logging.h"
#include "tateyama/endpoint/common/pointer_comp.h"
#include "tateyama/endpoint/ipc/metrics/ipc_metrics.h"
#include "ipc_worker.h"

namespace tateyama::endpoint::ipc::bootstrap {

/**
 * @brief ipc listener
 */
class ipc_listener : public tateyama::endpoint::common::listener_common {
public:
    /**
     * @brief Create an IPC listener.
     * @details Reads the ipc_endpoint and session sections of the configuration, creates the connection
     * container, and sets up the session status and the IPC metrics.
     * @param env the environment
     * @throws std::runtime_error if a required configuration item is missing or invalid
     */
    explicit ipc_listener(tateyama::framework::environment& env);

    /**
     * @brief Accept connections and start a worker thread for each session until termination is requested.
     * @details Waits for arrive_and_wait() of the other thread before listening. On termination,
     * requests shutdown of the workers and waits for all of them to finish.
     */
    void operator()()  override;

    /**
     * @brief Wait at the barrier shared by the listener thread and the thread that starts it.
     */
    void arrive_and_wait() override;

    /**
     * @brief Request termination of the listener via the connection queue.
     */
    void terminate() override;

    /**
     * @brief Print diagnostic information of the live sessions and the connection queue.
     * @param os the output stream
     */
    void print_diagnostic(std::ostream& os) override;

    /**
     * @brief Apply the function to each ongoing request of the workers not terminated.
     * @param func the function to be applied, which receives the request and its start time
     */
    void foreach_request(const callback& func) override;

private:
    tateyama::endpoint::common::configuration conf_;
    tateyama::endpoint::ipc::metrics::ipc_metrics ipc_metrics_;

    std::unique_ptr<connection_container> container_{};
    std::vector<std::shared_ptr<ipc_worker>> workers_{};
    std::set<std::shared_ptr<ipc_worker>, tateyama::endpoint::common::pointer_comp<ipc_worker>> undertakers_{};
    std::string database_name_;
    std::string proc_mutex_file_;
    std::size_t datachannel_buffer_size_{};
    std::size_t max_datachannel_buffers_{};
    std::mutex mtx_workers_{};
    std::mutex mtx_undertakers_{};

    boost::barrier sync{2};

    bool care_undertakers();
    void terminate_workers();
    void confirm_workers_termination();
};

}
