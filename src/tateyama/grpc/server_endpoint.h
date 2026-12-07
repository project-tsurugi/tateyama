/*
 * Copyright 2026-2026 Project Tsurugi.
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

#include <string_view>

#include <tateyama/framework/endpoint.h>

namespace tateyama::grpc {

/**
 * @brief the endpoint that starts and stops the gRPC server of grpc_server_resource.
 * @details as an endpoint, this starts after all resources and services have started,
 *     and shuts down before them, so that the services added to the gRPC server outlive the gRPC server.
 */
class grpc_server_endpoint : public framework::endpoint {
public:
    //@brief human readable label of this component
    static constexpr std::string_view component_label = "grpc_server_endpoint";

    bool setup(framework::environment& env) override;

    bool start(framework::environment& env) override;

    bool shutdown(framework::environment& env) override;

    [[nodiscard]] std::string_view label() const noexcept override;
};

} // namespace tateyama::grpc
