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
#include <tateyama/framework/server_component_registrar.h>

#include <memory>
#include <stdexcept>
#include <string>

#include <tateyama/framework/endpoint.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/resource.h>
#include <tateyama/framework/server.h>
#include <tateyama/framework/service.h>

#include <gtest/gtest.h>

namespace tateyama::framework {

class server_component_registrar_test : public ::testing::Test {
public:
    class test_resource : public resource {
    public:
        explicit test_resource(id_type id) : id_(id) {}
        [[nodiscard]] id_type id() const noexcept override { return id_; }
        bool setup(environment&) override { return true; }
        bool start(environment&) override { return true; }
        bool shutdown(environment&) override { return true; }
        [[nodiscard]] std::string_view label() const noexcept override { return "test_resource"; }
    private:
        id_type id_;
    };

    class test_service : public service {
    public:
        explicit test_service(id_type id) : id_(id) {}
        [[nodiscard]] id_type id() const noexcept override { return id_; }
        bool operator()(std::shared_ptr<request>, std::shared_ptr<response>) override { return true; }
        bool setup(environment&) override { return true; }
        bool start(environment&) override { return true; }
        bool shutdown(environment&) override { return true; }
        [[nodiscard]] std::string_view label() const noexcept override { return "test_service"; }
    private:
        id_type id_;
    };

    class test_endpoint : public endpoint {
    public:
        bool setup(environment&) override { return true; }
        bool start(environment&) override { return true; }
        bool shutdown(environment&) override { return true; }
        [[nodiscard]] std::string_view label() const noexcept override { return "test_endpoint"; }
    };

    static constexpr component::id_type first_id = component::max_system_reserved_id + 1;
};

TEST_F(server_component_registrar_test, add) {
    server svr{};
    server_component_registrar registrar{svr};
    auto r = std::make_shared<test_resource>(first_id);
    auto s = std::make_shared<test_service>(first_id);
    registrar.add_resource(r);
    registrar.add_service(s);
    registrar.add_endpoint(std::make_shared<test_endpoint>());

    EXPECT_EQ(svr.find_resource_by_id(first_id), r);
    EXPECT_EQ(svr.find_service_by_id(first_id), s);
    EXPECT_FALSE(registrar.violation());
}

TEST_F(server_component_registrar_test, resource_reserved_id) {
    server svr{};
    server_component_registrar registrar{svr};
    EXPECT_THROW(registrar.add_resource(std::make_shared<test_resource>(component::max_system_reserved_id)), std::runtime_error);

    EXPECT_FALSE(svr.find_resource_by_id(component::max_system_reserved_id));
    EXPECT_TRUE(registrar.violation());
}

TEST_F(server_component_registrar_test, resource_duplicate_id) {
    server svr{};
    auto r = std::make_shared<test_resource>(first_id);
    svr.add_resource(r);
    server_component_registrar registrar{svr};
    EXPECT_THROW(registrar.add_resource(std::make_shared<test_resource>(first_id)), std::runtime_error);

    EXPECT_EQ(svr.find_resource_by_id(first_id), r);
    EXPECT_TRUE(registrar.violation());
}

TEST_F(server_component_registrar_test, service_reserved_id) {
    server svr{};
    server_component_registrar registrar{svr};
    EXPECT_THROW(registrar.add_service(std::make_shared<test_service>(component::max_system_reserved_id)), std::runtime_error);

    EXPECT_FALSE(svr.find_service_by_id(component::max_system_reserved_id));
    EXPECT_TRUE(registrar.violation());
}

TEST_F(server_component_registrar_test, service_duplicate_id) {
    server svr{};
    auto s = std::make_shared<test_service>(first_id);
    svr.add_service(s);
    server_component_registrar registrar{svr};
    EXPECT_THROW(registrar.add_service(std::make_shared<test_service>(first_id)), std::runtime_error);

    EXPECT_EQ(svr.find_service_by_id(first_id), s);
    EXPECT_TRUE(registrar.violation());
}

TEST_F(server_component_registrar_test, same_id_different_kinds) {
    server svr{};
    server_component_registrar registrar{svr};
    registrar.add_resource(std::make_shared<test_resource>(first_id));
    registrar.add_service(std::make_shared<test_service>(first_id));

    EXPECT_FALSE(registrar.violation());
}

TEST_F(server_component_registrar_test, violation_remains_after_exception_is_ignored) {
    server svr{};
    server_component_registrar registrar{svr};
    try {
        registrar.add_resource(std::make_shared<test_resource>(0));
    } catch (std::runtime_error const&) {
        // an additional library might ignore the exception
    }
    registrar.add_resource(std::make_shared<test_resource>(first_id));

    EXPECT_TRUE(registrar.violation());
}

TEST_F(server_component_registrar_test, violation_is_the_first_one) {
    server svr{};
    server_component_registrar registrar{svr};
    std::string first{};
    try {
        registrar.add_resource(std::make_shared<test_resource>(0));
    } catch (std::runtime_error const& e) {
        first = e.what();
    }
    try {
        registrar.add_service(std::make_shared<test_service>(0));
    } catch (std::runtime_error const&) {
        // ignored
    }

    ASSERT_TRUE(registrar.violation());
    EXPECT_EQ(*registrar.violation(), first);
}

TEST_F(server_component_registrar_test, null_components) {
    server svr{};
    server_component_registrar registrar{svr};
    EXPECT_THROW(registrar.add_resource(nullptr), std::runtime_error);
    EXPECT_THROW(registrar.add_service(nullptr), std::runtime_error);
    EXPECT_THROW(registrar.add_endpoint(nullptr), std::runtime_error);

    EXPECT_TRUE(registrar.violation());
}

} // namespace tateyama::framework
