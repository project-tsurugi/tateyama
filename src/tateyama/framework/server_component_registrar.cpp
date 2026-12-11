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
#include "server_component_registrar.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace tateyama::framework {

server_component_registrar::server_component_registrar(server& svr) noexcept :
    server_(std::addressof(svr))
{}

void server_component_registrar::add_resource(std::shared_ptr<resource> target) {
    if (! target) {
        fail("null resource");
    }
    auto id = target->id();
    if (id <= component::max_system_reserved_id) {
        fail("resource " + std::string{target->label()} + " has a reserved ID: " + std::to_string(id));
    }
    if (server_->find_resource_by_id(id)) {
        fail("resource " + std::string{target->label()} + " has the same ID as another resource: " + std::to_string(id));
    }
    server_->add_resource(std::move(target));
}

void server_component_registrar::add_service(std::shared_ptr<service> target) {
    if (! target) {
        fail("null service");
    }
    auto id = target->id();
    if (id <= component::max_system_reserved_id) {
        fail("service " + std::string{target->label()} + " has a reserved ID: " + std::to_string(id));
    }
    if (server_->find_service_by_id(id)) {
        fail("service " + std::string{target->label()} + " has the same ID as another service: " + std::to_string(id));
    }
    server_->add_service(std::move(target));
}

void server_component_registrar::add_endpoint(std::shared_ptr<endpoint> target) {
    if (! target) {
        fail("null endpoint");
    }
    server_->add_endpoint(std::move(target));
}

std::optional<std::string> const& server_component_registrar::violation() const noexcept {
    return violation_;
}

void server_component_registrar::fail(std::string const& message) {
    if (! violation_) {
        violation_ = message;
    }
    throw std::runtime_error(message);
}

} // namespace tateyama::framework
