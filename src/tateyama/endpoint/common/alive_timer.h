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

#include <mutex>
#include <chrono>

#include <tateyama/session/context.h>

namespace tateyama::endpoint::common {

class alive_timer {
public:
    explicit alive_timer(std::size_t timeout);

    void update_expiration_time(bool force = false);

    bool is_expiration_time_over();

    [[nodiscard]] std::uint64_t next_expiration() const noexcept;

private:
    std::chrono::seconds timeout_;
    bool enable_timeout_;
    std::optional<tateyama::session::session_context::expiration_time_type> expiration_time_opt_{};
};

}  // tateyama::endpoint::common
