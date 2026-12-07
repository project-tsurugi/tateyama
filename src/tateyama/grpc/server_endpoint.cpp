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
#include "server_endpoint.h"

#include <tateyama/framework/environment.h>
#include <tateyama/grpc/server_resource.h>

namespace tateyama::grpc {

bool grpc_server_endpoint::setup(framework::environment&) {
    return true;
}

bool grpc_server_endpoint::start(framework::environment& env) {
    if (auto resource = env.resource_repository().find<grpc_server_resource>(); resource) {
        return resource->start_server();
    }
    return true;
}

bool grpc_server_endpoint::shutdown(framework::environment& env) {
    if (auto resource = env.resource_repository().find<grpc_server_resource>(); resource) {
        resource->stop_server();
    }
    return true;
}

std::string_view grpc_server_endpoint::label() const noexcept {
    return component_label;
}

} // namespace tateyama::grpc
