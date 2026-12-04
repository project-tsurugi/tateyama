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

#include "response.h"

namespace tateyama::endpoint::common {

response::response(std::size_t index, const configuration& conf)
    : index_(index), conf_(conf) {
}

void response::session_id(std::size_t id) {
    session_id_ = id;
}

bool response::check_cancel() const {
    return cancel_;
}

tateyama::status response::add_blob(std::unique_ptr<tateyama::api::server::blob_info> blob) {
    if (!conf_.allow_blob_privileged_) {
        return tateyama::status::operation_denied;
    }
    try {
        blobs_.emplace(std::move(blob));
        return tateyama::status::ok;
    } catch (std::exception &ex) {
        return tateyama::status::unknown;
    }
}

void response::cancel() noexcept {
    VLOG_LP(log_trace) << "set cancel flag for session " << session_id_;
    cancel_ = true;
}

bool response::is_completed() noexcept {
    return completed_ && !data_channel_;
}

void response::set_completed() noexcept {
    completed_ = true;
}

void response::set_state(state s) {
    state_ = s;
}

std::string_view response::state_label() noexcept {
    using namespace std::string_view_literals;

    switch (state_) {
    case state::no_data_channel: return "data channel is not used"sv;
    case state::to_be_used: return "data channel is to be used"sv;
    case state::acquired: return "data channel is acquired"sv;
    case state::released: return "data channel is released"sv;
    case state::acquire_failed: return "acqure_channel failed"sv;
    case state::release_failed: return "release_channel failed"sv;
    }
    std::abort();
}

}  // namespace tateyama::endpoint::common
