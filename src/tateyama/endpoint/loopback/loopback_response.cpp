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

#include <glog/logging.h>
#include <tateyama/logging_helper.h>

#include "loopback_response.h"

namespace tateyama::endpoint::loopback {

tateyama::status loopback_response::acquire_channel(std::string_view name,
                                                    std::shared_ptr<tateyama::api::server::data_channel> &ch,
                                                    std::size_t max_writer_count) {
    if (max_writer_count > (UINT8_MAX + 1)) {
        LOG_LP(ERROR) << "too large writer count (" << max_writer_count << ") given";
        return tateyama::status::unknown;
    }

    std::unique_lock<std::mutex> lock(mtx_channel_map_);
    if (channel_map_.find(name) != channel_map_.cend()) {
        // already acquired the same name channel
        return tateyama::status::not_found;
    }
    auto data_channel = std::make_shared<loopback_data_channel>(name);
    ch = data_channel;
    channel_map_.try_emplace(data_channel->name(), std::move(data_channel));
    return tateyama::status::ok;
}

tateyama::status loopback_response::release_channel(tateyama::api::server::data_channel &ch) {
    auto data_channel = dynamic_cast<loopback_data_channel*>(&ch);
    if (data_channel == nullptr) {  // not a channel acquired from this response
        return tateyama::status::not_found;
    }
    auto &name = data_channel->name();
    //
    {
        std::unique_lock<std::mutex> lock(mtx_channel_map_);
        auto it = channel_map_.find(name);
        if (it == channel_map_.cend() || it->second.get() != data_channel) {
            return tateyama::status::not_found;
        }
        channel_map_.erase(it);
    }
    {
        std::unique_lock<std::mutex> lock(mtx_committed_data_map_);
        committed_data_map_.try_emplace(name, data_channel->release_committed_data());
    }
    return tateyama::status::ok;
}

std::map<std::string, std::vector<std::string>, std::less<>> loopback_response::release_all_committed_data() noexcept {
    std::map<std::string, std::vector<std::string>, std::less<>> result { };
    std::unique_lock<std::mutex> lock(mtx_committed_data_map_);  // release_channel() may run concurrently
    committed_data_map_.swap(result);
    return result;
}

} // namespace tateyama::endpoint::loopback

namespace tateyama::endpoint::loopback {

void loopback_response::session_id(std::size_t id) {
    session_id_ = id;
}

std::size_t loopback_response::session_id() const noexcept {
    return session_id_;
}

tateyama::status loopback_response::body_head(std::string_view body_head) {
    body_head_ = body_head;
    return tateyama::status::ok;
}

std::string_view loopback_response::body_head() const noexcept {
    return body_head_;
}

tateyama::status loopback_response::body(std::string_view body) {
    body_ = body;
    return tateyama::status::ok;
}

std::string_view loopback_response::body() const noexcept {
    return body_;
}

void loopback_response::error(proto::diagnostics::Record const& record) {
    error_rec_ = record;
}

proto::diagnostics::Record const& loopback_response::error() const noexcept {
    return error_rec_;
}

bool loopback_response::check_cancel() const {
    return false;
}

tateyama::status loopback_response::add_blob([[maybe_unused]] std::unique_ptr<tateyama::api::server::blob_info> blob) {
    return tateyama::status::ok;
}

std::map<std::string, std::vector<std::string>, std::less<>> const& loopback_response::all_committed_data() const noexcept {
    return committed_data_map_;
}

}  // namespace tateyama::endpoint::loopback
