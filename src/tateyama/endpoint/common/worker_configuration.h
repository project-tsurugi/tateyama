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

#include <stdexcept>
#include <memory>

#include <data_relay_grpc/blob_relay/service.h>
#include <data_relay_grpc/common/session.h>
#include <tateyama/grpc/blob_relay/service_adapter.h>
#include <tateyama/session/resource/bridge.h>

#include <tateyama/api/configuration.h>
#include <tateyama/configuration/configuration_provider.h>
#include <tateyama/api/server/session_store.h>
#include <tateyama/session/variable_set.h>
#include <tateyama/authentication/resource/bridge.h>

#include "session_info_impl.h"

namespace tateyama::endpoint::common {

enum class connection_type : std::uint32_t {
    /**
     * @brief undefined type.
     */
    undefined = 0U,

    /**
     * @brief IPC connection.
     */
    ipc,

    /**
     * @brief stream (TCP/IP) connection.
     */
    stream,
};

class alignas(64) configuration {
public:
    configuration(connection_type con, tateyama::framework::environment& env);
    void set_timeout(std::size_t refresh_timeout, std::size_t max_refresh_timeout);
    void set_authentication_timeout(std::size_t timeout);
    void allow_blob_privileged(bool allow);
    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept;

    // for initialization
    static api::server::database_info const& database_info(tateyama::framework::environment& env);
    static std::shared_ptr<tateyama::authentication::resource::bridge> authentication_bridge(tateyama::framework::environment& env);
    static std::shared_ptr<data_relay_grpc::blob_relay::blob_relay_service> blob_service(tateyama::framework::environment& env);

private:
    const connection_type con_;
    const std::shared_ptr<tateyama::session::resource::bridge> session_;
    const tateyama::api::server::database_info& database_info_;
    const std::shared_ptr<authentication::resource::bridge> auth_;
    const administrators administrators_;
    const std::shared_ptr<data_relay_grpc::blob_relay::blob_relay_service> blob_relay_service_;
    bool enable_timeout_{};
    bool allow_blob_privileged_{};
    std::size_t refresh_timeout_{};
    std::size_t max_refresh_timeout_{};
    std::size_t authentication_timeout_{};

    // for blob_relay
    bool blob_relay_enabled_{};
    std::string blob_relay_endpoint_{};
    bool blob_relay_secure_{};
    std::map<std::string, std::string> blob_relay_streaming_params_{};

    friend class worker_common;
    friend class request;
    friend class response;
    friend class resources;
};


class resources {
public:
    class blob_session_container {
    public:
        explicit blob_session_container(data_relay_grpc::common::blob_session& blob_session);
        ~blob_session_container();
        blob_session_container(blob_session_container const&) = delete;
        blob_session_container(blob_session_container&&) = delete;
        blob_session_container& operator = (blob_session_container const&) = delete;
        blob_session_container& operator = (blob_session_container&&) = delete;

        [[nodiscard]] data_relay_grpc::common::blob_session& blob_session() const;
    private:
        data_relay_grpc::common::blob_session& blob_session_;
    };

    enum class blob_transfer_type {
        does_not_use = 0,
        privileged = 1,
        blob_relay_streaming = 2,
    };

    resources(const configuration& config, std::size_t session_id, std::string_view conn_info);

    [[nodiscard]] std::size_t session_id() const noexcept;
    [[nodiscard]] session_info_impl& session_info() noexcept;
    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept;
    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept;
    void blob_session(data_relay_grpc::common::blob_session& blob_session_created);
    [[nodiscard]] data_relay_grpc::common::blob_session& blob_session() const;
    void blob_transfer(blob_transfer_type type);
    [[nodiscard]] blob_transfer_type blob_transfer() const noexcept;

private:
    // session id
    const std::size_t session_id_;

    // session info
    session_info_impl session_info_;

    // session variable set
    tateyama::session::session_variable_set session_variable_set_;

    // session store
    tateyama::api::server::session_store session_store_{};

    // blob_session_container
    std::unique_ptr<blob_session_container> blob_session_container_{};

    // blob_transfer_type
    blob_transfer_type blob_transfer_type_{};

    static std::string_view connection_label(connection_type con);
};

}  // tateyama::endpoint::common
