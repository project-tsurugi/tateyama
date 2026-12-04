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

#include <cstddef>
#include <string>
#include <string_view>

#include <tateyama/api/server/request.h>

#include "tateyama/configuration/resource/database_info_impl.h"
#include "tateyama/endpoint/common/session_info_impl.h"

namespace tateyama::endpoint::loopback {

/**
 * @brief request object for loopback_endpoint
 */
class loopback_request: public tateyama::api::server::request {
public:
    /**
     * @brief create loopback_request
     * @param session_id session identifier of the request
     * @param service_id service identifier of the request
     * @param payload payload binary data of the request
     */
    loopback_request(std::size_t session_id, std::size_t service_id, std::string_view payload);

    /**
     * @brief accessor to session identifier
     */
    [[nodiscard]] std::size_t session_id() const override;

    /**
     * @brief accessor to target service identifier
     */
    [[nodiscard]] std::size_t service_id() const override;

    /**
     * @brief accessor to local identifier (dummy)
     */
    [[nodiscard]] std::size_t local_id() const override;

    /**
     * @brief accessor to the payload binary data
     * @return the view to the payload
     */
    [[nodiscard]] std::string_view payload() const override;

    /**
     * @brief accessor to the database information
     * @return the default-constructed database_info held by this request
     */
    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept override;

    /**
     * @brief accessor to the session information
     * @return the session_info of this request, built with the session identifier and "loopback" as the label
     */
    [[nodiscard]] tateyama::api::server::session_info const& session_info() const noexcept override;

    /**
     * @brief accessor to the session store
     * @return the session_store held by this request
     */
    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept override;

    /**
     * @brief accessor to the session variable set
     * @return the session_variable_set held by this request
     */
    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept override;

    /**
     * @brief check whether the blob with the given channel name exists (blob is not supported)
     * @return false always
     */
    [[nodiscard]] bool has_blob(std::string_view) const noexcept override;

    /**
     * @brief retrieve the blob with the given channel name (blob is not supported)
     * @return never returns
     * @throws std::runtime_error always, because blob is not supported with loopback endpoint
     */
    [[nodiscard]] tateyama::api::server::blob_info const& get_blob(std::string_view) const override;

private:
    const std::size_t session_id_;
    const std::size_t service_id_;
    const std::string payload_;

    const tateyama::configuration::resource::database_info_impl database_info_{};
    const tateyama::endpoint::common::administrators administrators_{"*"};
    const tateyama::endpoint::common::session_info_impl session_info_{session_id_, "loopback", "", administrators_};
    tateyama::api::server::session_store session_store_{};
    tateyama::session::session_variable_set session_variable_set_{};
};

} // namespace tateyama::endpoint::loopback
