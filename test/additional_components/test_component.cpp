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

// An additional library for tests of add_additional_components().
// The behavior is chosen by the macros given by test/CMakeLists.txt:
//   TEST_COMPONENT_NAME: the label of the components
//   TEST_COMPONENT_ID: the ID of the resource and the service
//   TEST_COMPONENT_IGNORE_FAILURE: if defined, the entry function ignores the exception from the registrar
//   TEST_COMPONENT_THROW: if defined, the entry function throws an exception
//   TEST_COMPONENT_NO_ENTRY: if defined, the library does not provide the entry function

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/component_registrar.h>
#include <tateyama/framework/environment.h>

namespace {

using namespace tateyama::framework;

// records the label to "[test_component] order" on setup, to observe the order of the components
void record(environment& env, std::string_view kind) {
    auto* section = env.configuration()->get_section("test_component");
    auto order = section->get<std::string>("order").value_or("");
    section->set("order", order + std::string{kind} + ":" + TEST_COMPONENT_NAME + ",");
}

class test_resource : public resource {
public:
    [[nodiscard]] id_type id() const noexcept override { return TEST_COMPONENT_ID; }
    bool setup(environment& env) override {
        record(env, "resource");
        return true;
    }
    bool start(environment&) override { return true; }
    bool shutdown(environment&) override { return true; }
    [[nodiscard]] std::string_view label() const noexcept override { return TEST_COMPONENT_NAME; }
};

class test_service : public service {
public:
    [[nodiscard]] id_type id() const noexcept override { return TEST_COMPONENT_ID; }
    bool operator()(std::shared_ptr<request>, std::shared_ptr<response>) override { return true; }
    bool setup(environment& env) override {
        record(env, "service");
        return true;
    }
    bool start(environment&) override { return true; }
    bool shutdown(environment&) override { return true; }
    [[nodiscard]] std::string_view label() const noexcept override { return TEST_COMPONENT_NAME; }
};

} // namespace

#ifndef TEST_COMPONENT_NO_ENTRY
extern "C" void tateyama_register_components(component_registrar& registrar) {
#ifdef TEST_COMPONENT_THROW
    (void) registrar;
    throw std::runtime_error("failure in " TEST_COMPONENT_NAME);
#else
#ifdef TEST_COMPONENT_IGNORE_FAILURE
    try {
        registrar.add_resource(std::make_shared<test_resource>());
    } catch (std::runtime_error const&) {
        // ignores the failure
    }
#else
    // registers the service first, to show that the order between different kinds does not matter
    registrar.add_service(std::make_shared<test_service>());
    registrar.add_resource(std::make_shared<test_resource>());
#endif
#endif
}
#endif
