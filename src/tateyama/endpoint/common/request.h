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

#include <chrono>
#include <string_view>
#include <filesystem>
#include <sstream>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>
#include <unistd.h>

#include <tateyama/api/server/request.h>
#include <tateyama/api/server/database_info.h>

#include "session_info_impl.h"
#include "tateyama/endpoint/common/endpoint_proto_utils.h"
#include "worker_configuration.h"
#include <tateyama/proto/framework/common.pb.h>

namespace tateyama::endpoint::common {
/**
 * @brief request object for common_endpoint
 */
class request : public tateyama::api::server::request {
    constexpr static std::uint64_t FRAMEWORK_SERVICE_MESSAGE_VERSION_MAJOR = 2;
    constexpr static std::uint64_t FRAMEWORK_SERVICE_MESSAGE_VERSION_MINOR = 1;

    class blob_info_impl : public tateyama::api::server::blob_info {
    public:
        blob_info_impl(std::string_view channel_name, std::filesystem::path path, bool temporary);
        
        [[nodiscard]] std::string_view channel_name() const noexcept override;
        [[nodiscard]] std::filesystem::path path() const noexcept override;
        [[nodiscard]] bool is_temporary() const noexcept override;
        void dispose() override;
    private:
        const std::string channel_name_{};
        const std::filesystem::path path_{};
        const bool temporary_{};
    };

public:
    enum class blob_error : std::int64_t {
        ok = 0,
        not_allowed,
        not_found,
        not_accessible,
        not_regular_file,
        tag_mismatch,
    };

    request(tateyama::endpoint::common::resources& resources,
            std::size_t local_id,
            const configuration& conf);

    [[nodiscard]] std::size_t session_id() const override;

    [[nodiscard]] std::size_t service_id() const override;

    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept override;

    [[nodiscard]] tateyama::api::server::session_info const& session_info() const noexcept override;

    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept override;

    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept override;

    [[nodiscard]] std::size_t local_id() const noexcept override;

    [[nodiscard]] bool has_blob(std::string_view channel_name) const noexcept override;

    [[nodiscard]] tateyama::api::server::blob_info const& get_blob(std::string_view name) const override;

    [[nodiscard]] std::chrono::system_clock::time_point start_at() const noexcept;

    [[nodiscard]] blob_error get_blob_error() const noexcept;

    [[nodiscard]] std::string blob_error_message() const noexcept;
    void remove_blob_file_in_session_store();

protected:
    const tateyama::api::server::session_info& session_info_;  // NOLINT(cppcoreguidelines-non-private-member-variables-in-classes,misc-non-private-member-variables-in-classes)

    tateyama::api::server::session_store& session_store_;  // NOLINT(cppcoreguidelines-non-private-member-variables-in-classes,misc-non-private-member-variables-in-classes)

    tateyama::session::session_variable_set& session_variable_set_;  // NOLINT(cppcoreguidelines-non-private-member-variables-in-classes,misc-non-private-member-variables-in-classes)

    void parse_framework_header(std::string_view message, parse_result& res);

private:
    const resources& resources_;
    std::size_t local_id_;
    std::chrono::system_clock::time_point start_at_;
    const configuration& conf_;

    std::size_t session_id_{};
    std::size_t service_id_{};
    std::map<std::string, std::pair<std::filesystem::path, bool>> blobs_{};
    blob_error blob_error_{blob_error::ok};
    std::filesystem::path causing_file_{};

    mutable std::unique_ptr<blob_info_impl> blob_info_{};

    class blob_handler {
    public:
        blob_handler(request* r, const std::string& name, bool temporary, const endpoint::common::resources& res);

        [[nodiscard]] blob_error operator()(const std::string &value);
        [[nodiscard]] blob_error operator()(const proto::framework::common::BlobRelayReference &value);

    private:
        request* request_;
        std::string_view name_;
        bool temporary_;
        const endpoint::common::resources& resources_;

        blob_error check_blob_path(const std::filesystem::path& p);
    };

    [[nodiscard]] std::string_view to_string_view(blob_error value) const noexcept;

    [[nodiscard]] std::string_view blob_transfer_mode() const noexcept;

    [[nodiscard]] static bool is_readable(const std::filesystem::path& p);

    std::vector<data_relay_grpc::common::blob_session::blob_id_type> blob_object_ids_{};

    friend class blob_handler;
};

}  // tateyama::endpoint::common
