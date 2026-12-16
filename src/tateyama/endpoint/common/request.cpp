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

#include "request.h"

namespace tateyama::endpoint::common {

bool request::has_blob(std::string_view channel_name) const noexcept {
    if (blob_error_ != blob_error::ok) {
        return false;
    }
    return blobs_.find(std::string(channel_name)) != blobs_.end();
}

tateyama::api::server::blob_info const& request::get_blob(std::string_view name) const {
    if (blob_error_ != blob_error::ok) {
        throw std::runtime_error(std::string(to_string_view(blob_error_)));
    }
    if(auto itr = blobs_.find(std::string(name)); itr != blobs_.end()) {
        blob_info_ = std::make_unique<blob_info_impl>(name, std::filesystem::path(itr->second.first), itr->second.second);
        return *blob_info_;
    }
    throw std::runtime_error("not found any blob entry with the given name");
}

std::string request::blob_error_message() const noexcept {
    std::ostringstream ss{};
    switch (blob_error_) {
    case blob_error::ok: return {""};
    case blob_error::not_allowed:
        ss << "BLOB handling in " << blob_transfer_mode() << " mode is not allowed";
        return ss.str();
    case blob_error::not_found: ss << "tsurugidb failed to receive BLOB file in " << blob_transfer_mode() << " mode (file not found)"; break;
    case blob_error::not_accessible: ss << "tsurugidb failed to receive BLOB file in " << blob_transfer_mode() << " mode (cannot read file)"; break;
    case blob_error::not_regular_file: ss << "tsurugidb failed to receive BLOB file in " << blob_transfer_mode() << " mode (not regular file)"; break;
    case blob_error::tag_mismatch: ss << "tsurugidb failed to receive BLOB file in " << blob_transfer_mode() << " mode (tag mismatch)"; break;
    }
    if (!causing_file_.string().empty()) {
        ss << ": " << causing_file_;
    }
    return ss.str();
}

void request::remove_blob_file_in_session_store() {
    if (!blob_object_ids_.empty()) {
        try {
            resources_.blob_session().remove(blob_object_ids_.begin(), blob_object_ids_.end());
        } catch (std::exception& ex) {
            LOG(INFO) << ex.what();
        }
        blob_object_ids_.clear();
    }
}

void request::parse_framework_header(std::string_view message, parse_result& res) {
    std::map<std::string, std::pair<std::variant<std::string, proto::framework::common::BlobRelayReference>, bool>> blobs_arrived{};
    if (parse_header(message, res, blobs_arrived)) {
        if (res.service_message_version_major_ > FRAMEWORK_SERVICE_MESSAGE_VERSION_MAJOR ||
            (res.service_message_version_major_ ==  FRAMEWORK_SERVICE_MESSAGE_VERSION_MAJOR && res.service_message_version_minor_ > FRAMEWORK_SERVICE_MESSAGE_VERSION_MINOR)) {
            using namespace std::string_literals;
            throw std::runtime_error("unacceptable service message version ("s +
                                     std::to_string(res.service_message_version_major_) + "."s +
                                     std::to_string(res.service_message_version_minor_) + ")"s);
        }
        session_id_ = res.session_id_;
        service_id_ = res.service_id_;

        if (!blobs_arrived.empty()) {
            for (auto&& e: blobs_arrived) {
                blob_error_ = std::visit(blob_handler(this, e.first, e.second.second, resources_), e.second.first);
                if (blob_error_ != blob_error::ok) {
                    // error, already set blob_error_ and causing_file_ in std::visit() */
                    return;
                }
            }
        }
        return;
    }
    throw std::runtime_error("error occurred while parsing a request message in Protocol Buffers");
}

request::blob_error request::blob_handler::operator()(const std::string &value) {
    if (!request_->conf_.allow_blob_privileged_ || resources_.blob_transfer() != resources::blob_transfer_type::privileged) {
        return blob_error::not_allowed;
    }

    std::filesystem::path p(value);
    auto error = check_blob_path(p);
    if (error == blob_error::ok) {
        auto& blobs = request_->blobs_;
        blobs.emplace(name_, std::make_pair(p, temporary_));
        return blob_error::ok;
    }
    request_->causing_file_ = p;
    return error;
}

request::blob_error request::blob_handler::operator()(const proto::framework::common::BlobRelayReference &value) {
    if (resources_.blob_transfer() != resources::blob_transfer_type::blob_relay_streaming) {
        return blob_error::not_allowed;
    }

    try {
        auto& blob_session = request_->resources_.blob_session();
        auto object_id = value.object_id();
        if (auto blob_path_opt = blob_session.find(object_id); blob_path_opt) {
            auto error = request_->blob_error_ = check_blob_path(std::filesystem::path(blob_path_opt.value()));
            if(error == blob_error::ok) {
                if (blob_session.compute_tag(object_id) == value.tag()) {
                    if (auto path_opt = blob_session.find(object_id); path_opt) {
                        auto& blobs = request_->blobs_;
                        blobs.emplace(name_, std::make_pair(path_opt.value(), temporary_));
                        request_->blob_object_ids_.emplace_back(object_id);
                        return blob_error::ok;
                    }
                    request_->causing_file_ = blob_path_opt.value();
                    return blob_error::not_found;
                }
                request_->causing_file_ = blob_path_opt.value();
                return blob_error::tag_mismatch;
            }
            request_->causing_file_ = blob_path_opt.value();
            return error;
        }
    } catch (std::runtime_error const& ex) {
        request_->blob_error_ = blob_error::not_allowed;
        // no blob session
        return blob_error::not_allowed;
    }
    request_->blob_error_ = blob_error::not_found;
    // causing_file_ can not be determined in this case
    return blob_error::not_found;
}

request::blob_error request::blob_handler::check_blob_path(const std::filesystem::path& p) {
    std::error_code ec{};
    if (std::filesystem::exists(p, ec) && !ec) {
	      if (request::is_readable(p)) {
            if (std::filesystem::is_regular_file(p, ec) && !ec) {
                if (!std::filesystem::is_symlink(p, ec) && !ec) {
                    return blob_error::ok;
                }
            }
            request_->causing_file_ = p.string();
            return blob_error::not_regular_file;
        }
        request_->causing_file_ = p.string();
        return blob_error::not_accessible;
    }
    request_->causing_file_ = p.string();
    return blob_error::not_found;
}

std::string_view request::blob_transfer_mode() const noexcept {
    using namespace std::string_view_literals;
    switch (resources_.blob_transfer()) {
        case endpoint::common::resources::blob_transfer_type::privileged: return "privileged"sv;
        case endpoint::common::resources::blob_transfer_type::blob_relay_streaming: return "blob_relay_streaming"sv;
        default: return "do not use"sv;
    }
}

std::string_view request::to_string_view(blob_error value) const noexcept {
    using namespace std::string_view_literals;
    switch (value) {
        case blob_error::ok: return "ok"sv;
        case blob_error::not_allowed: return "not_allowed"sv;
        case blob_error::not_found: return "not_found"sv;
        case blob_error::not_accessible: return "not_accessible"sv;
        case blob_error::not_regular_file: return "not_regular_file"sv;
        case blob_error::tag_mismatch: return "tag_mismatch"sv;
    }
    std::abort();
}

}  // namespace tateyama::endpoint::common
