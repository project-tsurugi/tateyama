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

#include <stdexcept>

#include "ipc_metrics.h"

namespace tateyama::endpoint::ipc::metrics {

// the metrics store of the metrics resource, which must have been registered to the environment
static tateyama::metrics::metrics_store& metrics_store_of(tateyama::framework::environment& env) {
    auto bridge = env.resource_repository().find<::tateyama::metrics::resource::bridge>();
    if (!bridge) {
        throw std::runtime_error("cannot find the metrics resource");
    }
    return bridge->metrics_store();
}

void ipc_metrics::session_count_aggregator::add(tateyama::metrics::metrics_metadata const&, double value) {
    value_ += value;
}

tateyama::metrics::metrics_aggregator::result_type ipc_metrics::session_count_aggregator::aggregate() {
    return value_ - 1.0;
}

ipc_metrics::ipc_memory_aggregator::ipc_memory_aggregator(std::size_t fixed, std::size_t proportional)
    : fixed_(static_cast<double>(fixed)), proportional_(static_cast<double>(proportional)) {
}

void ipc_metrics::ipc_memory_aggregator::add(tateyama::metrics::metrics_metadata const&, double value) {
    ipc_session_count_ = value;
}

tateyama::metrics::metrics_aggregator::result_type ipc_metrics::ipc_memory_aggregator::aggregate() {
    if(tateyama::metrics::service::ipc_correction) {
        return fixed_ + (ipc_session_count_ - 1.0) * proportional_;
    }
    return fixed_ + ipc_session_count_ * proportional_;
}

ipc_metrics::ipc_metrics(tateyama::framework::environment& env)
    : metrics_store_(metrics_store_of(env)),
      session_count_slot_(metrics_store_.register_item(tateyama::metrics::metrics_metadata{"ipc_session_count"s, "number of active ipc sessions"s,
                                                                                      std::vector<std::tuple<std::string, std::string>> {},
                                                                                      std::vector<std::string> {"session_count"s, "ipc_buffer_size"s},
                                                                                      false})) {
        metrics_store_.register_aggregation(tateyama::metrics::metrics_aggregation{"session_count", "number of active sessions", [](){return std::make_unique<session_count_aggregator>();}});
    }

void ipc_metrics::set_memory_parameters(std::size_t f, std::size_t p) noexcept {
    metrics_store_.register_aggregation(tateyama::metrics::metrics_aggregation{"ipc_buffer_size",
                                                                               "allocated buffer size for all IPC sessions",
                                                                               [f, p](){return std::make_unique<ipc_memory_aggregator>(f, p);}});
}

void ipc_metrics::increase() noexcept {
    session_count_++;
    session_count_slot_ = static_cast<double>(session_count_.load());
}

void ipc_metrics::decrease() noexcept {
    session_count_--;
    session_count_slot_ = static_cast<double>(session_count_.load());
}

}  // namespace tateyama::endpoint::ipc::metrics
