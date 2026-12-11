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

#include <memory>
#include <optional>
#include <string>

#include <tateyama/framework/component_registrar.h>
#include <tateyama/framework/server.h>

namespace tateyama::framework {

/**
 * @brief a component_registrar that adds the components of additional libraries to a server.
 * @details This accepts only the components outside the built-in system ones:
 *     the ID of each resource and service must be larger than component::max_system_reserved_id,
 *     which reserves the IDs for the built-in system resources and services,
 *     and must be different from those of the components of the same kind already added.
 *     Endpoints are added without such checks.
 *     This also remembers the first violation so that the caller can detect it even if the additional library
 *     ignores the exception.
 */
class server_component_registrar final : public component_registrar {
public:
    /**
     * @brief creates a new object.
     * @param svr the server to add the components to
     */
    explicit server_component_registrar(server& svr) noexcept;

    /**
     * @copydoc component_registrar::add_resource()
     * @throws std::runtime_error if the resource is null, its ID is not larger than component::max_system_reserved_id,
     *     or a resource with the same ID is already added
     */
    void add_resource(std::shared_ptr<resource> target) override;

    /**
     * @copydoc component_registrar::add_service()
     * @throws std::runtime_error if the service is null, its ID is not larger than component::max_system_reserved_id,
     *     or a service with the same ID is already added
     */
    void add_service(std::shared_ptr<service> target) override;

    /**
     * @copydoc component_registrar::add_endpoint()
     * @throws std::runtime_error if the endpoint is null
     */
    void add_endpoint(std::shared_ptr<endpoint> target) override;

    /**
     * @brief returns the first violation in the registration.
     * @return the message of the first violation, or empty if there is no violation
     */
    [[nodiscard]] std::optional<std::string> const& violation() const noexcept;

private:
    server* server_;
    std::optional<std::string> violation_{};

    [[noreturn]] void fail(std::string const& message);
};

} // namespace tateyama::framework
