/*
 * Copyright 2018-2023 Project Tsurugi.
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

#include <sstream>

#include <tateyama/api/server/session_info.h>
#include "administrators.h"

namespace tateyama::endpoint::common {

class worker_common;

/**
 * @brief session_info_impl
 */
class session_info_impl : public tateyama::api::server::session_info {
public:
    session_info_impl(std::size_t id, std::string_view con_type, std::string_view con_info, const tateyama::endpoint::common::administrators& administrators);

    [[nodiscard]] id_type id() const noexcept override;

    [[nodiscard]] std::string_view label() const noexcept override;

    [[nodiscard]] std::string_view application_name() const noexcept override;

    [[nodiscard]] time_type start_at() const noexcept override;

    [[nodiscard]] std::string_view connection_type_name() const noexcept override;

    [[nodiscard]] std::string_view connection_information() const noexcept override;

    [[nodiscard]] std::optional<std::string_view> username() const noexcept override;

    [[nodiscard]] tateyama::api::server::user_type user_type() const noexcept override;

private:
    // server internal info.
    const id_type id_;

    const std::string connection_type_name_;

    const time_type start_at_{std::chrono::system_clock::now()};

    std::string connection_information_;

    const administrators& administrators_;

    // provided by the client
    std::string connection_label_{};

    std::string application_name_{};

    std::string user_name_{};
    std::optional<std::string_view> user_name_opt_{std::nullopt};

protected:
    void label(std::string_view str);
    void application_name(std::string_view name);
    void connection_information(std::string_view info);
    void user_name(const std::string& name);

    friend class worker_common;
};

inline std::ostream& operator<<(std::ostream& out, const session_info_impl& info) {
    std::stringstream ss;
    auto name_opt = info.username();
    ss << "session_info["
       << static_cast<std::size_t>(info.id()) << ","
       << info.connection_type_name() << ", "
       << info.connection_information() << ": "
       << info.label() << ","
       << info.application_name() << ","
       << (name_opt ? name_opt.value() : "")
       << "]";
    return out << ss.str();
}

}
