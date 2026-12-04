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
    /**
     * @brief create a new object
     * @param timeout the timeout in seconds, 0 disables the timeout; if enabled, the expiration time is set to now + timeout
     */
    explicit alive_timer(std::size_t timeout);

    /**
     * @brief update the expiration time to now + timeout, if the timeout is enabled
     * @details unless force is true, the expiration time is only extended (never shortened),
     * and is not set if it has not been set yet.
     * @param force if true, set the expiration time unconditionally
     */
    void update_expiration_time(bool force = false);

    /**
     * @brief returns whether the expiration time has passed
     * @return true if the expiration time is set and the current time is past it, false otherwise
     */
    bool is_expiration_time_over();

    /**
     * @brief returns the expiration time
     * @return the expiration time in milliseconds since the clock's epoch, or 0 if the timeout is disabled or the expiration time is not set
     */
    [[nodiscard]] std::uint64_t next_expiration() const noexcept;

private:
    std::chrono::seconds timeout_;
    bool enable_timeout_;
    std::optional<tateyama::session::session_context::expiration_time_type> expiration_time_opt_{};
};

}  // tateyama::endpoint::common
