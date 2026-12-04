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

#include "loopback_request.h"

namespace tateyama::endpoint::loopback {

loopback_request::loopback_request(std::size_t session_id, std::size_t service_id, std::string_view payload)
    : session_id_(session_id), service_id_(service_id), payload_(payload) {
}

std::size_t loopback_request::session_id() const {
    return session_id_;
}

std::size_t loopback_request::service_id() const {
    return service_id_;
}

std::size_t loopback_request::local_id() const {
    return 0;
}

std::string_view loopback_request::payload() const {
    return payload_;
}

tateyama::api::server::database_info const& loopback_request::database_info() const noexcept {
    return database_info_;
}

tateyama::api::server::session_info const& loopback_request::session_info() const noexcept {
    return session_info_;
}

tateyama::api::server::session_store& loopback_request::session_store() noexcept {
    return session_store_;
}

tateyama::session::session_variable_set& loopback_request::session_variable_set() noexcept {
    return session_variable_set_;
}

bool loopback_request::has_blob(std::string_view) const noexcept {
    return false;
}

tateyama::api::server::blob_info const& loopback_request::get_blob(std::string_view) const {
    throw std::runtime_error("blob is not supported with loopback endpoint");
}

}  // namespace tateyama::endpoint::loopback
