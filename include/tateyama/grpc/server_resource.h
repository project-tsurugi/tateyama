/*
 * Copyright 2025-2026 Project Tsurugi.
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

#include <grpcpp/grpcpp.h>
#include <vector>

#include <tateyama/framework/component_ids.h>
#include <tateyama/framework/resource.h>

namespace tateyama::grpc {

class resource_impl;

/**
 * @brief a resource that holds the gRPC server and the services added to it.
 * @details this resource does not start the gRPC server in its component lifecycle; start_server() does.
 *     on shutdown(), it defensively tries to stop the gRPC server in case it is still running.
 */
class grpc_server_resource : public framework::resource {
public:
    static constexpr id_type tag = framework::resource_id_grpc_server;

    //@brief human readable label of this component
    static constexpr std::string_view component_label = "grpc_server_resource";

    /**
     * @brief create object
     */
    grpc_server_resource();
    
    /**
     * @brief returns whether the gRPC server is enabled in the configuration.
     * @return the value of `grpc_server.enabled`, or `false` before setup()
     */
    [[nodiscard]] bool enabled() const noexcept;

    /**
      * @brief add a service to the gRPC server..
      * @details services can be added until start_server() is called.
      *     the service must be kept alive until the gRPC server stops.
      *     adding the same service again is ignored.
      * @param service the service to be registered
      * @throw std::runtime_error if start_server() has already been called
      */
    void add_service(::grpc::Service* service);

    /**
     * @brief starts the gRPC server with the services added so far.
     * @details this does not start the gRPC server if it is not enabled, or has already been started.
     *     restarting the gRPC server after it has stopped, or after it failed to start, is not supported.
     * @return true if the gRPC server has started, or does not need to start,
     *     false if it failed to start, or if it is started again after it stopped or failed to start
     */
    bool start_server();

    /**
     * @brief stops the gRPC server, waiting for the running RPCs.
     * @details this does nothing if the gRPC server has not been started, or has already been stopped.
     */
    void stop_server();

    bool setup(framework::environment& env) override;

    bool start(framework::environment& env) override;

    bool shutdown(framework::environment& env) override;

    [[nodiscard]] framework::component::id_type id() const noexcept override;

    [[nodiscard]] std::string_view label() const noexcept override;

private:
    std::unique_ptr<resource_impl, void(*)(resource_impl*)> impl_;
};

} // namespace
