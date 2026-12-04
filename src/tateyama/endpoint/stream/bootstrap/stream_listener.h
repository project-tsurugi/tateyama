/*
 * Copyright 2018-2024 Project Tsurugi.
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
#include <string>
#include <exception>
#include <functional>
#include <mutex>
#include <chrono>
#include <vector>
#include <set>
#include <csignal>

#include <boost/thread/barrier.hpp>

#include <gflags/gflags.h>
#include <glog/logging.h>

#include <tateyama/logging.h>
#include <tateyama/utils/boolalpha.h>
#include <tateyama/configuration/configuration_provider.h>

#include "tateyama/endpoint/common/listener_common.h"
#include "tateyama/endpoint/common/logging.h"
#include "tateyama/endpoint/common/pointer_comp.h"
#include "tateyama/endpoint/stream/stream_response.h"
#include "tateyama/endpoint/stream/metrics/stream_metrics.h"
#include "stream_worker.h"

namespace tateyama::endpoint::stream::bootstrap {

// should be in sync one in bootstrap
struct stream_endpoint_context {
    std::unordered_map<std::string, std::string> options_{};
};

/**
 * @brief stream endpoint provider
 * @details
 */
class stream_listener : public tateyama::endpoint::common::listener_common {
    static constexpr std::size_t connection_socket_timeout = 1000;

public:
    /**
     * @brief Construct a new object.
     * @details Reads the stream_endpoint and session sections of the configuration and creates
     * the connection_socket listening on the configured port. The process exits if the
     * stream_endpoint section, port or threads is missing.
     * @param env the environment
     * @throws std::runtime_error if other required configuration entries are missing or the socket cannot be bound
     */
    explicit stream_listener(tateyama::framework::environment& env);

    /**
     * @brief Destruct the object, closing the listening socket.
     */
    ~stream_listener() override;

    stream_listener(stream_listener const& other) = delete;
    stream_listener& operator=(stream_listener const& other) = delete;
    stream_listener(stream_listener&& other) noexcept = delete;
    stream_listener& operator=(stream_listener&& other) noexcept = delete;

    /**
     * @brief Body of the listener thread.
     * @details Accepts connections and starts a stream_worker thread for each of them until
     * termination is requested. If all worker entries are in use, a worker that declines the session
     * is started instead. On termination, requests the workers to terminate and waits for them.
     */
    void operator()() override;

    /**
     * @brief Wait on the startup barrier shared with the listener thread.
     */
    void arrive_and_wait() override;

    /**
     * @brief Request the listener thread to terminate.
     */
    void terminate() override;

    /**
     * @brief Print diagnostics of the live sessions and the connection status.
     * @param os the output stream
     */
    void print_diagnostic(std::ostream& os) override;

    /**
     * @brief Apply the callback function to the ongoing requests of the workers not terminated.
     * @param func the callback function that receives session_id and request
     */
    void foreach_request(const callback& func) override;

private:
    tateyama::endpoint::common::configuration conf_;
    tateyama::endpoint::stream::metrics::stream_metrics stream_metrics_;

    std::size_t session_id_{};
    std::unique_ptr<connection_socket> connection_socket_{};
    std::vector<std::shared_ptr<stream_worker>> workers_{};  // filled by the listener thread and emptied by the worker threads, under mtx_workers_
    std::set<std::shared_ptr<stream_worker>, tateyama::endpoint::common::pointer_comp<stream_worker>> undertakers_{};
    std::mutex mtx_workers_{};
    std::mutex mtx_undertakers_{};

    boost::barrier sync{2};

    bool care_undertakers();
    void terminate_workers();
    void confirm_workers_termination();
};

}
