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
#include <string_view>

#include <tateyama/framework/endpoint.h>
#include <tateyama/framework/resource.h>
#include <tateyama/framework/service.h>

namespace tateyama::framework {

/**
 * @brief an interface to register additional components to the server.
 * @details An additional library provides the entry function (see component_entry_name), which receives this object
 *     and registers its components through it.
 *     The ID of each resource and service must be larger than component::max_system_reserved_id (255),
 *     as the IDs up to it are reserved for the built-in system components,
 *     and must be different from those of the components of the same kind already added to the server.
 *     Otherwise, the registration fails with an exception, and the server will not start.
 *     The registered components are placed after the components registered before, in the order of registration,
 *     for each kind of components (resource, service, and endpoint).
 */
class component_registrar {
public:
    /**
     * @brief creates a new object.
     */
    component_registrar() = default;

    /**
     * @brief destroys this object.
     */
    virtual ~component_registrar() = default;

    component_registrar(component_registrar const&) = delete;
    component_registrar& operator=(component_registrar const&) = delete;
    component_registrar(component_registrar&&) = delete;
    component_registrar& operator=(component_registrar&&) = delete;

    /**
     * @brief registers a resource.
     * @param target the resource to register
     * @throws std::runtime_error if the resource cannot be registered
     */
    virtual void add_resource(std::shared_ptr<resource> target) = 0;

    /**
     * @brief registers a service.
     * @param target the service to register
     * @throws std::runtime_error if the service cannot be registered
     */
    virtual void add_service(std::shared_ptr<service> target) = 0;

    /**
     * @brief registers an endpoint.
     * @param target the endpoint to register
     * @throws std::runtime_error if the endpoint cannot be registered
     */
    virtual void add_endpoint(std::shared_ptr<endpoint> target) = 0;
};

/**
 * @brief the name of the entry function that an additional library provides.
 * @details The entry function must be declared as `extern "C"`, and have the type of component_entry_type.
 *     The declaration is in this header: tateyama_register_components().
 */
constexpr inline std::string_view component_entry_name = "tateyama_register_components";

/**
 * @brief the type of the entry function that an additional library provides.
 */
using component_entry_type = void(component_registrar&);

} // namespace tateyama::framework

/**
 * @brief makes a function visible from the outside of the shared library that defines it.
 * @details This is put on the declaration of tateyama_register_components(), so that the entry function of an
 *     additional library is found even if the library is built with `-fvisibility=hidden`.
 *     The definition of the entry function does not need this.
 */
#define TATEYAMA_SYMBOL_EXPORT __attribute__((visibility("default")))  // NOLINT(cppcoreguidelines-macro-usage)

/**
 * @brief the entry function that an additional library provides to register its components.
 * @details An additional library defines this function, and registers its components through the given registrar.
 *     Every resource and service registered here must have an ID larger than
 *     tateyama::framework::component::max_system_reserved_id (255).
 *     The additional library must be built with the same build of tateyama as the server.
 *     This function is exported by this declaration (see TATEYAMA_SYMBOL_EXPORT),
 *     even if the additional library is built with `-fvisibility=hidden`.
 * @param registrar the registrar to register the components
 * @throws std::runtime_error if the components cannot be registered
 */
extern "C" TATEYAMA_SYMBOL_EXPORT void tateyama_register_components(
    ::tateyama::framework::component_registrar& registrar);
