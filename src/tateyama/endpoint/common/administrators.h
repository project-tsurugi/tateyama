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

#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <stdexcept>

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/trim.hpp>

#include <tateyama/api/configuration.h>

namespace tateyama::endpoint::common {
/**
 * @brief An object to store the administrator's user name
 */
class administrators {
  public:
    /**
     * @brief create a new object from the authentication section of the configuration
     * @details if authentication.enabled is false, or cfg is nullptr, every user is treated as an administrator;
     * otherwise the comma separated names in authentication.administrators are registered.
     * @param cfg the configuration
     * @throws std::runtime_error if authentication.enabled is not found, or authentication is enabled
     * and authentication.administrators is not found or empty
     */
    explicit administrators(const std::shared_ptr<api::configuration::whole>& cfg)
        : administrators(administrator_names(cfg)) {
    }
    /**
     * @brief create a new object from a list of administrator names
     * @param names comma separated administrator names (each name is trimmed), or "*" to treat every user as an administrator
     * @throws std::runtime_error if names is empty
     */
    explicit administrators(const std::string& names);

    /**
     * @brief returns whether the given user is an administrator
     * @param name the user name
     * @return true if name is registered as an administrator, or if every user is treated as an administrator ("*"),
     * false otherwise
     */
    [[nodiscard]] bool is_administrator(std::string_view name) const noexcept;

  private:
    std::set<std::string> names_{};
    bool no_authentication_{};

    static std::string administrator_names(const std::shared_ptr<api::configuration::whole>& cfg);
};

}  // tateyama::endpoint::common
