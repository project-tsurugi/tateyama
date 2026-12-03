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

#include "session_info_impl.h"

namespace tateyama::endpoint::common {

session_info_impl::session_info_impl(std::size_t id, std::string_view con_type, std::string_view con_info, const tateyama::endpoint::common::administrators& administrators)
    : id_(id), connection_type_name_(con_type), connection_information_(con_info), administrators_(administrators) {
}

tateyama::api::server::session_info::id_type session_info_impl::id() const noexcept { return id_; }

std::string_view session_info_impl::label() const noexcept { return connection_label_; }

std::string_view session_info_impl::application_name() const noexcept { return application_name_; }

tateyama::api::server::session_info::time_type session_info_impl::start_at() const noexcept { return start_at_; }

std::string_view session_info_impl::connection_type_name() const noexcept { return connection_type_name_; }

std::string_view session_info_impl::connection_information() const noexcept { return connection_information_; }

std::optional<std::string_view> session_info_impl::username() const noexcept { return user_name_opt_; }

tateyama::api::server::user_type session_info_impl::user_type() const noexcept {
    if (user_name_opt_) {
        return administrators_.is_administrator(user_name_opt_.value()) ? tateyama::api::server::user_type::administrator : tateyama::api::server::user_type::standard;
    }
    return tateyama::api::server::user_type::administrator;
}

void session_info_impl::label(std::string_view str) {
    connection_label_ = str;
}

void session_info_impl::application_name(std::string_view name) {
    application_name_ = name;
}

void session_info_impl::connection_information(std::string_view info) {
    connection_information_ = info;
}

void session_info_impl::user_name(const std::string& name) {
    user_name_ = name;
    user_name_opt_ = user_name_;
}

}  // namespace tateyama::endpoint::common
