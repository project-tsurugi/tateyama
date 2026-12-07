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
#include <memory>
#include <sstream>
#include <string>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/boot_mode.h>
#include <tateyama/framework/server.h>
#include <tateyama/grpc/server_resource.h>

#include <gtest/gtest.h>
#include <tateyama/test_utils/utility.h>

namespace tateyama::grpc {

class grpc_server_resource_test : public ::testing::Test {
public:
    void TearDown() override {
        if (server_) { server_->shutdown(); }
    }
protected:
    std::shared_ptr<grpc_server_resource> prepare_server(bool grpc_enabled) {
        std::stringstream ss{};
        ss << "[grpc_server]\nenabled=" << (grpc_enabled ? "true" : "false") << "\n";
        auto cfg = std::make_shared<api::configuration::whole>(ss, test_utils::default_configuration_for_tests);
        server_ = std::make_unique<framework::server>(framework::boot_mode::database_server, cfg);
        auto resource = std::make_shared<grpc_server_resource>();
        server_->add_resource(resource);
        return resource;
    }
    std::unique_ptr<framework::server> server_{};
};

TEST_F(grpc_server_resource_test, enabled) {
    auto resource = prepare_server(true);
    EXPECT_FALSE(resource->enabled());  // not yet set up
    ASSERT_TRUE(server_->setup());
    EXPECT_TRUE(resource->enabled());
}

TEST_F(grpc_server_resource_test, disabled) {
    auto resource = prepare_server(false);
    ASSERT_TRUE(server_->setup());
    EXPECT_FALSE(resource->enabled());
}

}  // namespace tateyama::grpc
