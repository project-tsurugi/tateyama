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
#include <chrono>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/boot_mode.h>
#include <tateyama/framework/component_ids.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/resource.h>
#include <tateyama/framework/server.h>
#include <tateyama/grpc/server_resource.h>
#include "tateyama/proto/grpc/ping_service.grpc.pb.h"
#include "tateyama/grpc/server_endpoint.h"

#include <gtest/gtest.h>
#include <tateyama/test_utils/utility.h>

namespace tateyama::grpc {

namespace {

// a gRPC service that is not registered by the server itself
using any_service = tateyama::grpc::proto::PingService::Service;

// a resource registered after grpc_server_resource, like additional components,
// which adds a gRPC service in start() and records whether the gRPC server answers
class probe_resource : public framework::resource {
public:
    explicit probe_resource(std::string target) : target_(std::move(target)) {}

    bool setup(framework::environment& env) override {
        server_ = env.resource_repository().find<grpc_server_resource>();
        return static_cast<bool>(server_);
    }
    bool start(framework::environment&) override {
        ping_at_start_ = ping();
        server_->add_service(&service_);
        return true;
    }
    bool shutdown(framework::environment&) override {
        shutdown_called_ = true;
        ping_at_shutdown_ = ping();
        return true;
    }
    [[nodiscard]] id_type id() const noexcept override { return max_system_reserved_id + 1; }
    [[nodiscard]] std::string_view label() const noexcept override { return "probe_resource"; }
    [[nodiscard]] any_service& service() noexcept { return service_; }

    // returns true if the gRPC server answers, false if no gRPC server is listening, or throws otherwise
    [[nodiscard]] bool ping() const {
        // use a local subchannel pool, not to reuse a subchannel that failed to connect in the previous call
        ::grpc::ChannelArguments args{};
        args.SetInt(GRPC_ARG_USE_LOCAL_SUBCHANNEL_POOL, 1);
        auto stub = tateyama::grpc::proto::PingService::NewStub(
            ::grpc::CreateCustomChannel(target_, ::grpc::InsecureChannelCredentials(), args));
        tateyama::grpc::proto::PingRequest request{};
        tateyama::grpc::proto::PingResponse response{};
        ::grpc::ClientContext context{};
        context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds{3});
        auto code = stub->Ping(&context, request, &response).error_code();
        // PingService is registered without implementation, so the gRPC server answers UNIMPLEMENTED
        // (OK is also accepted, in case it is implemented)
        if (code == ::grpc::StatusCode::UNIMPLEMENTED || code == ::grpc::StatusCode::OK) {
            return true;
        }
        if (code == ::grpc::StatusCode::UNAVAILABLE) {
            return false;
        }
        throw std::runtime_error("unexpected status code of PingService: " + std::to_string(code));
    }

    // initialized to true, so that the tests fail if they are not recorded
    bool ping_at_start_{true};  // NOLINT(misc-non-private-member-variables-in-classes)
    bool ping_at_shutdown_{true};  // NOLINT(misc-non-private-member-variables-in-classes)
    bool shutdown_called_{};  // NOLINT(misc-non-private-member-variables-in-classes)

private:
    std::string target_;
    std::shared_ptr<grpc_server_resource> server_{};
    any_service service_{};
};

}  // namespace

class grpc_server_endpoint_test : public ::testing::Test, public test_utils::utility {
public:
    void SetUp() override { temporary_.prepare(); }
    void TearDown() override {
        if (server_) { server_->shutdown(); }
        temporary_.clean();
    }
protected:
    void prepare_server(bool grpc_enabled) {
        std::stringstream ss{};
        auto target = "unix:" + path() + "/grpc.sock";
        ss << "[grpc_server]\nenabled=" << (grpc_enabled ? "true" : "false") << "\nlisten_address=" << target << "\n";
        auto cfg = std::make_shared<api::configuration::whole>(ss, test_utils::default_configuration_for_tests);
        server_ = std::make_unique<framework::server>(framework::boot_mode::database_server, cfg);
        resource_ = std::make_shared<grpc_server_resource>();
        probe_ = std::make_shared<probe_resource>(target);
        server_->add_resource(resource_);
        server_->add_resource(probe_);
        server_->add_endpoint(std::make_shared<grpc_server_endpoint>());
    }
    std::unique_ptr<framework::server> server_{};
    std::shared_ptr<grpc_server_resource> resource_{};
    std::shared_ptr<probe_resource> probe_{};
};

TEST_F(grpc_server_endpoint_test, starts_after_resources) {
    // the only service is added in start() of a resource, and the gRPC server starts with it after that
    prepare_server(true);
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    EXPECT_FALSE(probe_->ping_at_start_);
    EXPECT_TRUE(probe_->ping());
}

TEST_F(grpc_server_endpoint_test, stops_before_resources) {
    prepare_server(true);
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    ASSERT_TRUE(probe_->ping());
    ASSERT_TRUE(server_->shutdown());
    EXPECT_TRUE(probe_->shutdown_called_);
    EXPECT_FALSE(probe_->ping_at_shutdown_);
}

TEST_F(grpc_server_endpoint_test, disabled) {
    prepare_server(false);
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    EXPECT_FALSE(probe_->ping());
    ASSERT_TRUE(server_->shutdown());
    EXPECT_TRUE(probe_->shutdown_called_);
}

TEST_F(grpc_server_endpoint_test, shutdown_without_start) {
    // shutdown before start (e.g. after a failed setup) does not prevent the gRPC server from starting later
    prepare_server(true);
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->shutdown());
    EXPECT_FALSE(probe_->ping());
    ASSERT_TRUE(server_->start());
    EXPECT_TRUE(probe_->ping());
}

TEST_F(grpc_server_endpoint_test, restart_is_rejected) {
    prepare_server(true);
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    ASSERT_TRUE(server_->shutdown());
    EXPECT_FALSE(resource_->start_server());
    EXPECT_FALSE(probe_->ping());
}

TEST_F(grpc_server_endpoint_test, same_service_added_twice) {
    // the probe adds the same service again in start()
    prepare_server(true);
    resource_->add_service(&probe_->service());
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    EXPECT_TRUE(probe_->ping());
}

TEST_F(grpc_server_endpoint_test, without_resource) {
    // the endpoint does nothing if grpc_server_resource is not registered
    std::stringstream ss{"[grpc_server]\nenabled=true\n"};
    auto cfg = std::make_shared<api::configuration::whole>(ss, test_utils::default_configuration_for_tests);
    server_ = std::make_unique<framework::server>(framework::boot_mode::database_server, cfg);
    server_->add_endpoint(std::make_shared<grpc_server_endpoint>());
    ASSERT_TRUE(server_->setup());
    ASSERT_TRUE(server_->start());
    EXPECT_TRUE(server_->shutdown());
}

}  // namespace tateyama::grpc
