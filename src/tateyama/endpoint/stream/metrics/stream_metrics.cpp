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

#include "stream_metrics.h"

namespace tateyama::endpoint::stream::metrics {

// the metrics store of the metrics resource, which must have been registered to the environment
static tateyama::metrics::metrics_store& metrics_store_of(tateyama::framework::environment& env) {
    auto bridge = env.resource_repository().find<::tateyama::metrics::resource::bridge>();
    if (!bridge) {
        throw std::runtime_error("cannot find the metrics resource");
    }
    return bridge->metrics_store();
}

stream_metrics::stream_metrics(tateyama::framework::environment& env)
    : metrics_store_(metrics_store_of(env)),
      session_count_(metrics_store_.register_item(session_count_metadata_))
      {
}

void stream_metrics::increase() noexcept {
    count_++;
    session_count_ = static_cast<double>(count_.load());
}

void stream_metrics::decrease() noexcept {
    count_--;
    session_count_ = static_cast<double>(count_.load());
}

}  // namespace tateyama::endpoint::stream::metrics
