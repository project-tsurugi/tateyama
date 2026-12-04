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

#include <atomic>

#include <tateyama/framework/resource.h>
#include <tateyama/framework/environment.h>
#include <tateyama/metrics/metrics_store.h>

#include "tateyama/metrics/service/core.h"
#include "tateyama/metrics/resource/bridge.h"

namespace tateyama::endpoint::ipc::bootstrap {
    class ipc_listener;
}

namespace tateyama::endpoint::ipc::metrics {
using namespace std::literals::string_literals;

/**
 * @brief an object in charge of metrics chores
 */
class ipc_metrics {
    // for session_count
    class session_count_aggregator : public tateyama::metrics::metrics_aggregator {
    public:
        /**
         * @brief Add the value of a metrics item to the sum.
         * @param value the value of the metrics item
         */
        void add(tateyama::metrics::metrics_metadata const&, double value) override;

        /**
         * @brief Returns the number of active sessions.
         * @return the sum of the added values minus 1
         */
        result_type aggregate() override;
      private:
        double value_{};
    };
    // for ipc_memory
    class ipc_memory_aggregator : public tateyama::metrics::metrics_aggregator {
    public:
        /**
         * @brief Create an aggregator of the buffer size allocated for IPC sessions.
         * @param fixed the memory size allocated regardless of the number of sessions
         * @param proportional the memory size allocated per session
         */
        ipc_memory_aggregator(std::size_t fixed, std::size_t proportional);
        ipc_memory_aggregator() = delete;

        /**
         * @brief Set the number of IPC sessions.
         * @param value the number of IPC sessions, which replaces the value previously added
         */
        void add(tateyama::metrics::metrics_metadata const&, double value) override;

        /**
         * @brief Returns the buffer size allocated for all IPC sessions.
         * @return fixed + (number of sessions) * proportional, where the number of sessions is
         * decreased by 1 if tateyama::metrics::service::ipc_correction is true
         */
        result_type aggregate() override;
      private:
        double fixed_;
        double proportional_{};
        double ipc_session_count_{};
    };

  public:
    /**
     * @brief Create an ipc_metrics object.
     * @details Registers the ipc_session_count metrics item and the session_count aggregation
     * to the metrics store found in the resource repository of the environment.
     * @param env the environment
     */
    explicit ipc_metrics(tateyama::framework::environment& env);

  private:
    tateyama::metrics::metrics_store& metrics_store_;
    tateyama::metrics::metrics_item_slot& session_count_slot_;

    std::atomic_long session_count_{};

    void set_memory_parameters(std::size_t f, std::size_t p) noexcept;
    void increase() noexcept;
    void decrease() noexcept;
    
    friend class tateyama::endpoint::ipc::bootstrap::ipc_listener;
};

}
