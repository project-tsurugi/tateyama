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
        /**
         * @brief create a new object
         * @param channel_name the blob channel name
         * @param path the path of the blob file
         * @param temporary whether the blob file is temporary
         */
        blob_info_impl(std::string_view channel_name, std::filesystem::path path, bool temporary)
            : channel_name_(channel_name), path_(std::move(path)), temporary_(temporary) {
        }
        
        [[nodiscard]] std::string_view channel_name() const noexcept override {
            return channel_name_;
        }
        [[nodiscard]] std::filesystem::path path() const noexcept override {
            return path_;
        }
        [[nodiscard]] bool is_temporary() const noexcept override {
            return temporary_;
        }
        void dispose() override {
        }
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

    /**
     * @brief create a new object, recording the current time as the request start time
     * @param resources the session resources (session info, session store, session variable set, blob session)
     * @param local_id the local id of this request
     * @param conf the worker configuration
     */
    request(tateyama::endpoint::common::resources& resources,
            std::size_t local_id,
            const configuration& conf)
        : session_info_(resources.session_info()), session_store_(resources.session_store()), session_variable_set_(resources.session_variable_set()),
          resources_(resources), local_id_(local_id), start_at_(std::chrono::system_clock::now()), conf_(conf) {
    }

    [[nodiscard]] std::size_t session_id() const override {
        return session_id_;
    }

    [[nodiscard]] std::size_t service_id() const override {
        return service_id_;
    }

    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept override {
        return conf_.database_info();
    }

    [[nodiscard]] tateyama::api::server::session_info const& session_info() const noexcept override {
        return session_info_;
    }

    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept override {
        return session_store_;
    }

    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept override {
        return session_variable_set_;
    }

    [[nodiscard]] std::size_t local_id() const noexcept override {
        return local_id_;
    }

    [[nodiscard]] bool has_blob(std::string_view channel_name) const noexcept override;

    [[nodiscard]] tateyama::api::server::blob_info const& get_blob(std::string_view name) const override;

    /**
     * @brief returns the time when this request was created
     * @return the request start time
     */
    [[nodiscard]] std::chrono::system_clock::time_point start_at() const noexcept {
        return start_at_;
    }

    /**
     * @brief returns the error that occurred while receiving blobs
     * @return the blob error, blob_error::ok if none
     */
    [[nodiscard]] blob_error get_blob_error() const noexcept {
        return blob_error_;
    }

    /**
     * @brief returns the message describing the blob error
     * @return the error message including the blob transfer mode and the causing file (if known), or an empty string if no error
     */
    [[nodiscard]] std::string blob_error_message() const noexcept;

    /**
     * @brief remove the blobs received via blob relay streaming from the blob session
     * @details an exception thrown during removal is logged and not propagated.
     */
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
        /**
         * @brief create a new object
         * @param r the request to which the received blob is registered
         * @param name the blob channel name, must outlive this object
         * @param temporary whether the blob file is temporary
         * @param res the session resources
         */
        blob_handler(request* r, const std::string& name, bool temporary, const endpoint::common::resources& res)
            : request_(r), name_(name), temporary_(temporary), resources_(res) {
        }

        /**
         * @brief handle a blob passed by file path (privileged mode)
         * @details on success, registers the blob to the request; on error, records the path as the causing file.
         * @param value the path of the blob file
         * @return blob_error::ok on success, not_allowed if privileged blob transfer is not allowed or not in use,
         * otherwise the error found when checking the file
         */
        [[nodiscard]] blob_error operator()(const std::string &value);

        /**
         * @brief handle a blob passed by blob relay reference (blob_relay_streaming mode)
         * @details looks up the object in the blob session, checks the file and its tag, and on success registers
         * the blob to the request and records the object id; also sets the request's blob error in some paths.
         * @param value the blob relay reference (object id and tag)
         * @return blob_error::ok on success, not_allowed if blob relay streaming is not in use or there is no blob session,
         * not_found if the object is not found, tag_mismatch if the tag does not match, otherwise the error found when checking the file
         */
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

    [[nodiscard]] static bool is_readable(const std::filesystem::path& p) {
        return access(p.c_str(), R_OK) == 0;
    }

    std::vector<data_relay_grpc::common::blob_session::blob_id_type> blob_object_ids_{};

    friend class blob_handler;
};

}  // tateyama::endpoint::common
