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
    /**
     * @brief create a new object
     * @details sets up the session bridge, database info, authentication bridge, administrators and blob relay service
     * from the environment, and reads the blob relay settings from the grpc_server and blob_relay sections.
     * @param con the connection type
     * @param env the framework environment
     * @throws std::runtime_error if no configuration_provider is found or the administrators setting is invalid
     */
    configuration(connection_type con, tateyama::framework::environment& env);

    /**
     * @brief enable the session timeout and set its parameters
     * @param refresh_timeout the refresh timeout in seconds
     * @param max_refresh_timeout the maximum refresh timeout in seconds
     * @throws std::runtime_error if either value is less than 120
     */
    void set_timeout(std::size_t refresh_timeout, std::size_t max_refresh_timeout);

    /**
     * @brief set the authentication timeout
     * @param timeout the authentication timeout in seconds
     */
    void set_authentication_timeout(std::size_t timeout) {
        authentication_timeout_ = timeout;
    }

    /**
     * @brief set whether privileged blob transfer is allowed
     * @param allow true to allow
     */
    void allow_blob_privileged(bool allow) {
        allow_blob_privileged_ = allow;
    }

    /**
     * @brief returns the database info
     * @return the database info
     */
    [[nodiscard]] tateyama::api::server::database_info const& database_info() const noexcept {
        return database_info_;
    }

    // for initialization
    /**
     * @brief returns the database info provided by the configuration_provider in the environment
     * @param env the framework environment
     * @return the database info
     * @throws std::runtime_error if no configuration_provider is found
     */
    static api::server::database_info const& database_info(tateyama::framework::environment& env);

    /**
     * @brief returns the authentication bridge if authentication is enabled
     * @param env the framework environment
     * @return the authentication bridge, or nullptr if authentication.enabled is not set or false
     */
    static std::shared_ptr<tateyama::authentication::resource::bridge> authentication_bridge(tateyama::framework::environment& env);

    /**
     * @brief returns the blob relay service from the service adapter in the environment
     * @param env the framework environment
     * @return the blob relay service, or nullptr if no service adapter is found
     */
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
        /**
         * @brief create a new object
         * @param blob_session the blob session to hold
         */
        explicit blob_session_container(data_relay_grpc::common::blob_session& blob_session)
            : blob_session_(blob_session) {
        }
        /**
         * @brief destruct the object, disposing the held blob session
         */
        ~blob_session_container() {
            blob_session_.dispose();
        }
        blob_session_container(blob_session_container const&) = delete;
        blob_session_container(blob_session_container&&) = delete;
        blob_session_container& operator = (blob_session_container const&) = delete;
        blob_session_container& operator = (blob_session_container&&) = delete;

        /**
         * @brief returns the held blob session
         * @return the blob session
         */
        [[nodiscard]] data_relay_grpc::common::blob_session& blob_session() const {
            return blob_session_;
        }
    private:
        data_relay_grpc::common::blob_session& blob_session_;
    };

    enum class blob_transfer_type {
        does_not_use = 0,
        privileged = 1,
        blob_relay_streaming = 2,
    };

    /**
     * @brief create a new object
     * @details sets up the session info and creates the session variable set from the session variable declarations
     * (an empty set if no session bridge is available).
     * @param config the worker configuration
     * @param session_id the session id
     * @param conn_info the connection information
     */
    resources(const configuration& config, std::size_t session_id, std::string_view conn_info)
        : session_id_(session_id),
          session_info_(session_id_, connection_label(config.con_), conn_info, config.administrators_),
          session_variable_set_(config.session_ ? config.session_->sessions_core().variable_declarations().make_variable_set() : tateyama::session::session_variable_set{}) {
    }

    /**
     * @brief returns the session id
     * @return the session id
     */
    [[nodiscard]] std::size_t session_id() const noexcept {
        return session_id_;
    }

    /**
     * @brief returns the session info
     * @return the session info
     */
    [[nodiscard]] session_info_impl& session_info() noexcept {
        return session_info_;
    }

    /**
     * @brief returns the session store
     * @return the session store
     */
    [[nodiscard]] tateyama::api::server::session_store& session_store() noexcept {
        return session_store_;
    }

    /**
     * @brief returns the session variable set
     * @return the session variable set
     */
    [[nodiscard]] tateyama::session::session_variable_set& session_variable_set() noexcept {
        return session_variable_set_;
    }

    /**
     * @brief set the blob session
     * @details the blob session is held in a container that disposes it when replaced or destructed.
     * @param blob_session_created the blob session
     */
    void blob_session(data_relay_grpc::common::blob_session& blob_session_created) {
        blob_session_container_ = std::make_unique<blob_session_container>(blob_session_created);
    }

    /**
     * @brief returns the blob session
     * @return the blob session
     * @throws std::runtime_error if no blob session has been set
     */
    [[nodiscard]] data_relay_grpc::common::blob_session& blob_session() const;

    /**
     * @brief set the blob transfer type
     * @param type the blob transfer type
     */
    void blob_transfer(blob_transfer_type type) {
        blob_transfer_type_ = type;
    }

    /**
     * @brief returns the blob transfer type
     * @return the blob transfer type
     */
    [[nodiscard]] blob_transfer_type blob_transfer() const noexcept {
        return blob_transfer_type_;
    }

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
