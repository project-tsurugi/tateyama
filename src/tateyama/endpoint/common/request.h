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
        /**
         * @brief create a new object
         * @param channel_name the blob channel name
         * @param path the path of the blob file
         * @param temporary whether the blob file is temporary
         */
        blob_info_impl(std::string_view channel_name, std::filesystem::path path, bool temporary);
        
        /**
         * @brief returns the blob channel name
         * @return the channel name
         */
        [[nodiscard]] std::string_view channel_name() const noexcept override;
        /**
         * @brief returns the path of the blob file
         * @return the file path
         */
        [[nodiscard]] std::filesystem::path path() const noexcept override;
        /**
         * @brief returns whether the blob file is temporary
         * @return true if the blob file is temporary
         */
        [[nodiscard]] bool is_temporary() const noexcept override;
        /**
         * @brief does nothing in this implementation
         */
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

    /**
     * @brief create a new object, recording the current time as the request start time
     * @param resources the session resources (session info, session store, session variable set, blob session)
     * @param local_id the local id of this request
     * @param conf the worker configuration
     */
    request(tateyama::endpoint::common::resources& resources,
            std::size_t local_id,
            const configuration& conf);

    /**
     * @brief returns the session id taken from the framework header
     * @return the session id
     */
    [[nodiscard]] std::size_t session_id() const override;

    /**
     * @brief returns the service id taken from the framework header
     * @return the service id
     */
    [[nodiscard]] std::size_t service_id() const override;

    /**
     * @brief returns the database info held by the configuration
     * @return the database info
     */
    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept override;

    /**
     * @brief returns the session info of the session
     * @return the session info
     */
    [[nodiscard]] tateyama::api::server::session_info const& session_info() const noexcept override;

    /**
     * @brief returns the session store of the session
     * @return the session store
     */
    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept override;

    /**
     * @brief returns the session variable set of the session
     * @return the session variable set
     */
    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept override;

    /**
     * @brief returns the local id of this request
     * @return the local id
     */
    [[nodiscard]] std::size_t local_id() const noexcept override;

    /**
     * @brief returns whether a blob with the given channel name was received
     * @param channel_name the blob channel name
     * @return true if the blob exists, false if not found or a blob error has occurred
     */
    [[nodiscard]] bool has_blob(std::string_view channel_name) const noexcept override;

    /**
     * @brief returns the blob info for the given channel name
     * @details the returned object is held in this request and is replaced by the next call.
     * @param name the blob channel name
     * @return the blob info
     * @throws std::runtime_error if a blob error has occurred or the blob is not found
     */
    [[nodiscard]] tateyama::api::server::blob_info const& get_blob(std::string_view name) const override;

    /**
     * @brief returns the time when this request was created
     * @return the request start time
     */
    [[nodiscard]] std::chrono::system_clock::time_point start_at() const noexcept;

    /**
     * @brief returns the error that occurred while receiving blobs
     * @return the blob error, blob_error::ok if none
     */
    [[nodiscard]] blob_error get_blob_error() const noexcept;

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
        blob_handler(request* r, const std::string& name, bool temporary, const endpoint::common::resources& res);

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

    [[nodiscard]] static bool is_readable(const std::filesystem::path& p);

    std::vector<data_relay_grpc::common::blob_session::blob_id_type> blob_object_ids_{};

    friend class blob_handler;
};

}  // tateyama::endpoint::common
