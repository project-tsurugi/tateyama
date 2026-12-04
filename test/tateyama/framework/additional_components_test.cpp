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
#include <tateyama/framework/additional_components.h>

#include <unistd.h>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/boot_mode.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/resource.h>
#include <tateyama/framework/server.h>
#include <tateyama/framework/service.h>

#include <gtest/gtest.h>

namespace tateyama::framework {

// the additional libraries for this test are built from test/additional_components/test_component.cpp
class additional_components_test : public ::testing::Test {
public:
    static std::filesystem::path library(std::string_view name) {
        return std::filesystem::path{TEST_COMPONENT_DIR} / (std::string{"test_component_"} + std::string{name} + ".so");
    }

    // a server whose components record the order of setup to "[test_component] order"
    std::unique_ptr<server> create_server() {
        cfg_ = api::configuration::create_configuration("", "[test_component]\norder=\n");
        auto svr = std::make_unique<server>(boot_mode::database_server, cfg_);
        svr->add_resource(std::make_shared<base_resource>());
        svr->add_service(std::make_shared<base_service>());
        return svr;
    }

    [[nodiscard]] std::string order() const {
        return cfg_->get_section("test_component")->get<std::string>("order").value_or("");
    }

    static void record(environment& env, std::string_view entry) {
        auto* section = env.configuration()->get_section("test_component");
        auto current = section->get<std::string>("order").value_or("");
        section->set("order", current + std::string{entry} + ",");
    }

    // the components added before the additional components
    class base_resource : public resource {
    public:
        static constexpr id_type tag = 1000;
        [[nodiscard]] id_type id() const noexcept override { return tag; }
        bool setup(environment& env) override {
            record(env, "resource:base");
            return true;
        }
        bool start(environment&) override { return true; }
        bool shutdown(environment&) override { return true; }
        [[nodiscard]] std::string_view label() const noexcept override { return "base_resource"; }
    };

    class base_service : public service {
    public:
        static constexpr id_type tag = 1000;
        [[nodiscard]] id_type id() const noexcept override { return tag; }
        bool operator()(std::shared_ptr<request>, std::shared_ptr<response>) override { return true; }
        bool setup(environment& env) override {
            record(env, "service:base");
            return true;
        }
        bool start(environment&) override { return true; }
        bool shutdown(environment&) override { return true; }
        [[nodiscard]] std::string_view label() const noexcept override { return "base_service"; }
    };

private:
    std::shared_ptr<api::configuration::whole> cfg_{};
};

TEST_F(additional_components_test, order) {
    auto svr = create_server();
    add_additional_components(*svr, {library("a"), library("b")});
    ASSERT_TRUE(svr->setup());

    EXPECT_EQ(order(), "resource:base,resource:a,resource:b,service:base,service:a,service:b,");
    svr->shutdown();
}

TEST_F(additional_components_test, empty) {
    auto svr = create_server();
    add_additional_components(*svr, {});
    ASSERT_TRUE(svr->setup());

    EXPECT_EQ(order(), "resource:base,service:base,");
    svr->shutdown();
}

TEST_F(additional_components_test, reserved_id) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("reserved")}), std::runtime_error);
}

TEST_F(additional_components_test, duplicate_id) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("duplicate")}), std::runtime_error);
}

TEST_F(additional_components_test, duplicate_id_without_conflict) {
    // the same library is loaded successfully if no component has the same ID
    server svr{};
    EXPECT_NO_THROW(add_additional_components(svr, {library("duplicate")}));
}

TEST_F(additional_components_test, relative_path) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {std::filesystem::path{"test_component_a.so"}}), std::runtime_error);
}

TEST_F(additional_components_test, ignored_failure) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("ignore")}), std::runtime_error);
}

TEST_F(additional_components_test, entry_throws) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("throw")}), std::runtime_error);
}

TEST_F(additional_components_test, no_entry) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("no_entry")}), std::runtime_error);
}

TEST_F(additional_components_test, same_library) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("b"), library("b")}), std::runtime_error);
}

TEST_F(additional_components_test, same_library_by_another_path) {
    auto link = std::filesystem::temp_directory_path()
        / ("additional_components_test_" + std::to_string(::getpid()) + ".so");
    std::filesystem::remove(link);
    std::filesystem::create_symlink(library("b"), link);
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("b"), link}), std::runtime_error);
    std::filesystem::remove(link);
}

TEST_F(additional_components_test, missing_library) {
    auto svr = create_server();
    EXPECT_THROW(add_additional_components(*svr, {library("missing")}), std::runtime_error);
}

} // namespace tateyama::framework
