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

#include "worker_configuration.h"

namespace tateyama::endpoint::common {

configuration::configuration(connection_type con, tateyama::framework::environment& env)
    : con_(con),
      session_(env.resource_repository().find<tateyama::session::resource::bridge>()),
      database_info_(database_info(env)),
      auth_(authentication_bridge(env)),
      administrators_(env.configuration()),
      blob_relay_service_(tateyama::endpoint::common::configuration::blob_service(env)) {

    if (const auto& cfg = env.configuration(); cfg) {
        // for blob_relay
        if (auto* grpc_server = cfg->get_section("grpc_server"); grpc_server) {
            auto grpc_enabled_opt = grpc_server->get<bool>("enabled");
            auto endpoint_opt = grpc_server->get<std::string>("endpoint");
            auto secure_opt = grpc_server->get<bool>("secure");
            auto* blob_relay = cfg->get_section("blob_relay");
            if (grpc_enabled_opt && endpoint_opt && secure_opt && blob_relay) {
                auto blob_relay_enabled_opt = blob_relay->get<bool>("enabled");
                auto stream_chunk_size_opt = blob_relay->get<std::string>("stream_chunk_size");
                if (blob_relay_enabled_opt) {
                    if (blob_relay_enabled_opt.value()) {
                        blob_relay_enabled_ = true;
                        blob_relay_endpoint_ = endpoint_opt.value();
                        blob_relay_secure_ = secure_opt.value();
                        if (stream_chunk_size_opt) {
                            using namespace std::literals::string_literals;
                            blob_relay_streaming_params_.emplace("stream_chunk_size"s, stream_chunk_size_opt.value());
                        }
                    }
                }
            }
        }
    }
}

void configuration::set_timeout(std::size_t refresh_timeout, std::size_t max_refresh_timeout) {
    if (refresh_timeout < 120) {
        throw std::runtime_error("section.refresh_timeout should be greater than or equal to 120");
    }
    if (max_refresh_timeout < 120) {
        throw std::runtime_error("section.max_refresh_timeout should be greater than or equal to 120");
    }
    enable_timeout_ = true;
    refresh_timeout_ = refresh_timeout;
    max_refresh_timeout_ = max_refresh_timeout;
}

api::server::database_info const& configuration::database_info(tateyama::framework::environment& env) {
    if (auto configuration_provider = env.resource_repository().find<tateyama::configuration::configuration_provider>(); configuration_provider) {
        return configuration_provider->database_info();
    }
    throw std::runtime_error("no configuration_provider");
}

std::shared_ptr<tateyama::authentication::resource::bridge> configuration::authentication_bridge(tateyama::framework::environment& env) {
    // treat as authentication disabled if the configuration or the authentication section is missing
    const auto& cfg = env.configuration();
    if (!cfg) {
        return nullptr;
    }
    auto* section = cfg->get_section("authentication");
    if (!section) {
        return nullptr;
    }
    if (auto enabled_opt = section->get<bool>("enabled"); enabled_opt) {
        if (enabled_opt.value()) {
            return env.resource_repository().find<tateyama::authentication::resource::bridge>();
        }
    }
    return nullptr;
}

std::shared_ptr<data_relay_grpc::blob_relay::blob_relay_service> configuration::blob_service(tateyama::framework::environment& env) {
    if (auto service_adapter = env.resource_repository().find<tateyama::grpc::blob_relay::service_adapter>(); service_adapter) {
        return service_adapter->blob_relay_service();
    }
    return nullptr;
}

data_relay_grpc::common::blob_session& resources::blob_session() const {
    if (blob_session_container_) {
        return blob_session_container_->blob_session();
    }
    throw std::runtime_error("no blob_session");
}

std::string_view resources::connection_label(connection_type con) {
    switch (con) {
    case connection_type::ipc:
        return "ipc";
    case connection_type::stream:
        return "tcp";
    default:
        return "";
    }
}

}  // namespace tateyama::endpoint::common
