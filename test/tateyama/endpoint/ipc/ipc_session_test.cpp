/*
 * Copyright 2018-2024 Project Tsurugi.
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

#include <atomic>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <chrono>

#include "tateyama/endpoint/ipc/bootstrap/ipc_worker.h"
#include "tateyama/endpoint/header_utils.h"
#include <tateyama/proto/endpoint/request.pb.h>
#include <tateyama/session/resource/bridge.h>
#include "ipc_client.h"

#include "tateyama/test_utils/test.h"

namespace tateyama::server {
class ipc_listener_for_session_test {
public:
    static void run(tateyama::endpoint::ipc::bootstrap::ipc_worker& worker) {
        worker.invoke([&]{
            worker.run();
            worker.delete_hook();
        });
    }
    static void wait(tateyama::endpoint::ipc::bootstrap::ipc_worker& worker) {
        while (!worker.is_terminated());
    }
};
}  // namespace tateyama::server

namespace tateyama::endpoint::ipc {

static constexpr std::size_t my_session_id = 123;

static constexpr std::string_view database_name = "ipc_session_test";
static constexpr std::size_t datachannel_buffer_size = 64 * 1024;
static constexpr std::string_view request_test_message = "abcdefgh";
static constexpr std::string_view response_test_message = "opqrstuvwxyz";
static constexpr std::size_t service_id_of_session_service = 100;

class service_for_ipc_session_test : public tateyama::framework::routing_service {
public:
    bool setup(tateyama::framework::environment&) override { return true; }
    bool start(tateyama::framework::environment&) override { return true; }
    bool shutdown(tateyama::framework::environment&) override { return true; }

    id_type id() const noexcept override { return service_id_of_session_service;  }
    bool operator ()(std::shared_ptr<tateyama::api::server::request> req,
                     std::shared_ptr<tateyama::api::server::response> res) override {
        req_ = req;
        res_ = res;
        EXPECT_EQ(local_id_++, req_->local_id());
        // do not respond to the request message here in this test
        {
            std::unique_lock<std::mutex> lock(mtx_);
            requested_.store(true);
            condition_.notify_one();
        }
        return true;
    }

    void wait_request_arrival() {
        std::unique_lock<std::mutex> lock(mtx_);
        condition_.wait(lock, [this]{ return requested_.load(); });
    }

    void accept_cancel() {
        if (!res_) {
            FAIL();
        }
        for (int i = 0; i < 10; i++) {
            if (res_->check_cancel()) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        EXPECT_TRUE(res_->check_cancel());

        tateyama::proto::diagnostics::Record record{};
        record.set_code(tateyama::proto::diagnostics::Code::OPERATION_CANCELED);
        record.set_message("cancel succeeded (test message)");
        res_->error(record);
    }
    void dispose_reqres() {
        req_ = nullptr;
        res_ = nullptr;
    }
    auto* get_response() {
        return res_.get();
    }
    void reply() {
        res_->body(response_test_message);
    }

private:
    std::shared_ptr<tateyama::api::server::request> req_{};
    std::shared_ptr<tateyama::api::server::response> res_{};
    std::atomic_bool requested_{};
    std::mutex mtx_{};
    std::condition_variable condition_{};
    std::size_t local_id_{1};  // taking account of handshake request which consumes one local_id.
};

class session_info_test_for_ipc : public tateyama::api::server::session_info {
public:
    session_info_test_for_ipc() {}
    [[nodiscard]] id_type id() const noexcept { return 111; }
    [[nodiscard]] std::string_view label() const noexcept { return "label"; }
    [[nodiscard]] std::string_view application_name() const noexcept { return "application name"; }
    [[nodiscard]] time_type start_at() const noexcept { return {}; }
    [[nodiscard]] std::string_view connection_type_name() const noexcept { return "connection_type_name"; }
    [[nodiscard]] std::string_view connection_information() const noexcept { return "connection_information"; }
    [[nodiscard]] std::optional<std::string_view> username() const noexcept { return "username"; }
    [[nodiscard]] tateyama::api::server::user_type user_type() const noexcept { return tateyama::api::server::user_type::administrator; }
};

class ipc_session_test : public tateyama::test_utils::Test {
    static constexpr std::size_t writer_count = 8;

    void SetUp() override {
        rv_ = ::system("if [ -f /dev/shm/ipc_session_test ]; then rm -f /dev/shm/ipc_session_test; fi");

        // server part
        std::string session_name{database_name};
        session_name += "-";
        session_name += std::to_string(my_session_id);
        auto wire = std::make_unique<bootstrap::server_wire_container_impl>(session_name, "dummy_mutex_file_name", datachannel_buffer_size, 16);
        session_bridge_ = std::make_shared<session::resource::bridge>();
        test_environment_.resource_repository().add(session_bridge_);
        conf_ = std::make_unique<tateyama::endpoint::common::configuration>(tateyama::endpoint::common::connection_type::ipc, test_environment_);
        worker_ = std::make_unique<tateyama::endpoint::ipc::bootstrap::ipc_worker>(service_, *conf_, my_session_id, std::move(wire));
        tateyama::server::ipc_listener_for_session_test::run(*worker_);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        client_ = std::make_unique<ipc_client>(database_name, my_session_id);
    }

    void TearDown() override {
        tateyama::server::ipc_listener_for_session_test::wait(*worker_);

        rv_ = ::system("if [ -f /dev/shm/ipc_session_test ]; then rm -f /dev/shm/ipc_session_test; fi");
    }

    int rv_;

protected:
    std::unique_ptr<tateyama::endpoint::common::configuration> conf_{};
    service_for_ipc_session_test service_{};
    std::unique_ptr<tateyama::endpoint::ipc::bootstrap::ipc_worker> worker_{};
    std::shared_ptr<session::resource::bridge> session_bridge_{};
    std::unique_ptr<ipc_client> client_{};
    session_info_test_for_ipc session_info_test_{};
};

TEST_F(ipc_session_test, cancel_request_reply) {
    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here

    // client part (send cancel)
    tateyama::proto::endpoint::request::Cancel cancel{};
    tateyama::proto::endpoint::request::Request endpoint_request{};
    endpoint_request.set_allocated_cancel(&cancel);
    client_->send(tateyama::framework::service_id_endpoint_broker, endpoint_request.SerializeAsString());
    (void)endpoint_request.release_cancel();

    service_.wait_request_arrival();
    // server part (send cancel success by error)
    service_.accept_cancel();

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};
    client_->receive(res, type);
    EXPECT_EQ(type, tateyama::proto::framework::response::Header::SERVER_DIAGNOSTICS);
    tateyama::proto::diagnostics::Record response{};
    if(!response.ParseFromString(res)) {
        FAIL();
    }
    EXPECT_EQ(response.code(), tateyama::proto::diagnostics::Code::OPERATION_CANCELED);

    worker_->terminate(tateyama::session::shutdown_request_type::forceful);
}

TEST_F(ipc_session_test, cancel_request_noreply) {
    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here

    // client part (send cancel)
    tateyama::proto::endpoint::request::Cancel cancel{};
    tateyama::proto::endpoint::request::Request endpoint_request{};
    endpoint_request.set_allocated_cancel(&cancel);
    client_->send(tateyama::framework::service_id_endpoint_broker, endpoint_request.SerializeAsString());
    (void)endpoint_request.release_cancel();

    service_.wait_request_arrival();
    // server part (dispose response object)
    service_.dispose_reqres();

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};
    client_->receive(res, type);
    EXPECT_EQ(type, tateyama::proto::framework::response::Header::SERVER_DIAGNOSTICS);
    tateyama::proto::diagnostics::Record response{};
    if(!response.ParseFromString(res)) {
        FAIL();
    }
    EXPECT_EQ(response.code(), tateyama::proto::diagnostics::Code::UNKNOWN);

    worker_->terminate(tateyama::session::shutdown_request_type::forceful);
}

TEST_F(ipc_session_test, forceful_shutdown_after_request) {
    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here
    service_.wait_request_arrival();

    // shutdown request
    std::shared_ptr<tateyama::session::session_context> session_context{};
    session_bridge_->session_shutdown(std::string(":") + std::to_string(my_session_id), session::shutdown_request_type::forceful, session_context, session_info_test_);

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_FALSE(worker_->is_terminated());

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    EXPECT_TRUE(service_.get_response()->check_cancel());

    // client part (send 2nd request)
    client_->send(service_id_of_session_service, std::string(request_test_message), 1);

    // client part (receive a response to the 2nd request)
    std::string res_for_2nd{};
    tateyama::proto::framework::response::Header::PayloadType type_for_2nd{};
    client_->receive(res_for_2nd, type_for_2nd);
    EXPECT_EQ(type_for_2nd, tateyama::proto::framework::response::Header::SERVER_DIAGNOSTICS);
    tateyama::proto::diagnostics::Record response{};
    if(!response.ParseFromString(res_for_2nd)) {
        FAIL();
    }
    EXPECT_EQ(response.code(), tateyama::proto::diagnostics::Code::SESSION_CLOSED);

    // server part (send dummy response message)
    service_.reply();

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};
    client_->receive(res, type);
    EXPECT_EQ(type, tateyama::proto::framework::response::Header::SERVICE_RESULT);
    EXPECT_EQ(res, response_test_message);

    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    EXPECT_TRUE(worker_->is_terminated());
}

TEST_F(ipc_session_test, forceful_shutdown_before_request) {
    // shutdown request
    std::shared_ptr<tateyama::session::session_context> session_context{};
    session_bridge_->session_shutdown(std::string(":") + std::to_string(my_session_id), session::shutdown_request_type::forceful, session_context, session_info_test_);

    // ensure shutdown request has been processed by the worker
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    EXPECT_TRUE(worker_->is_terminated());

    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};

    EXPECT_THROW(client_->receive(res, type), std::runtime_error);
}

TEST_F(ipc_session_test, graceful_shutdown_after_request) {
    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here
    service_.wait_request_arrival();

    // shutdown request
    std::shared_ptr<tateyama::session::session_context> session_context{};
    session_bridge_->session_shutdown(std::string(":") + std::to_string(my_session_id), session::shutdown_request_type::graceful, session_context, session_info_test_);

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_FALSE(worker_->is_terminated());

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    EXPECT_FALSE(service_.get_response()->check_cancel());

    // client part (send 2nd request)
    client_->send(service_id_of_session_service, std::string(request_test_message), 1);

    // client part (receive a response to the 2nd request)
    std::string res_for_2nd{};
    tateyama::proto::framework::response::Header::PayloadType type_for_2nd{};
    client_->receive(res_for_2nd, type_for_2nd);
    EXPECT_EQ(type_for_2nd, tateyama::proto::framework::response::Header::SERVER_DIAGNOSTICS);
    tateyama::proto::diagnostics::Record response{};
    if(!response.ParseFromString(res_for_2nd)) {
        FAIL();
    }
    EXPECT_EQ(response.code(), tateyama::proto::diagnostics::Code::SESSION_CLOSED);

    // server part (send dummy response message)
    service_.reply();

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};
    client_->receive(res, type);
    EXPECT_EQ(type, tateyama::proto::framework::response::Header::SERVICE_RESULT);
    EXPECT_EQ(res, response_test_message);

    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    EXPECT_TRUE(worker_->is_terminated());
}

static std::chrono::nanoseconds process_cpu_time() {
    struct timespec ts{};
    ::clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return std::chrono::seconds{ts.tv_sec} + std::chrono::nanoseconds{ts.tv_nsec};
}

// While waiting for the completion of an ongoing request after a shutdown request,
// the worker must not busy-loop, and must terminate soon after the request completes.
TEST_F(ipc_session_test, graceful_shutdown_waits_without_busy_loop) {
    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));
    service_.wait_request_arrival();

    // shutdown request from outside the communication partner (e.g. tgctl shutdown), which notifies the worker
    worker_->terminate(tateyama::session::shutdown_request_type::graceful);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // let the worker notice the shutdown request

    // the worker waits for the ongoing request; it must not consume CPU meanwhile
    auto cpu_before = process_cpu_time();
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    auto cpu_used = process_cpu_time() - cpu_before;
    EXPECT_LT(cpu_used, std::chrono::milliseconds(200)) << "cpu time used while waiting: " << std::chrono::duration_cast<std::chrono::milliseconds>(cpu_used).count() << " ms";
    EXPECT_FALSE(worker_->is_terminated());

    // server part (complete the ongoing request)
    service_.reply();
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};
    client_->receive(res, type);
    EXPECT_EQ(type, tateyama::proto::framework::response::Header::SERVICE_RESULT);
    service_.dispose_reqres();

    // the worker must terminate soon, not at the next timeout of peep() (2 seconds after the shutdown request),
    // which comes about 0.7 seconds after the reply in this test
    bool terminated{};
    for (int i = 0; i < 20; i++) {
        if (worker_->is_terminated()) {
            terminated = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(terminated);
}

TEST_F(ipc_session_test, graceful_shutdown_before_request) {
    // shutdown request
    std::shared_ptr<tateyama::session::session_context> session_context{};
    session_bridge_->session_shutdown(std::string(":") + std::to_string(my_session_id), session::shutdown_request_type::graceful, session_context, session_info_test_);

    // ensure shutdown request has been processed by the worker
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    EXPECT_TRUE(worker_->is_terminated());

    // client part (send request)
    client_->send(service_id_of_session_service, std::string(request_test_message));  // we do not care service_id nor request message here

    // client part (receive)
    std::string res{};
    tateyama::proto::framework::response::Header::PayloadType type{};

    EXPECT_THROW(client_->receive(res, type), std::runtime_error);
}

// Tests for a client that connects to the session but does not perform the handshake,
// such as a client that attempts an IPC connection during BOOTING_UP and then times out
// (https://github.com/project-tsurugi/tsurugi-issues/issues/1663).
class ipc_session_before_handshake_test : public tateyama::test_utils::Test {
    static constexpr std::size_t session_id = 124;

    void SetUp() override {
        std::string session_name{database_name};
        session_name += "-";
        session_name += std::to_string(session_id);
        auto wire = std::make_unique<bootstrap::server_wire_container_impl>(session_name, "dummy_mutex_file_name", datachannel_buffer_size, 16);
        session_bridge_ = std::make_shared<session::resource::bridge>();
        test_environment_.resource_repository().add(session_bridge_);
        conf_ = std::make_unique<tateyama::endpoint::common::configuration>(tateyama::endpoint::common::connection_type::ipc, test_environment_);
        worker_ = std::make_unique<tateyama::endpoint::ipc::bootstrap::ipc_worker>(service_, *conf_, session_id, std::move(wire));
        tateyama::server::ipc_listener_for_session_test::run(*worker_);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        client_ = std::make_unique<ipc_client>(database_name, session_id, true);  // skip the handshake
    }

    void TearDown() override {
        tateyama::server::ipc_listener_for_session_test::wait(*worker_);
    }

protected:
    std::unique_ptr<tateyama::endpoint::common::configuration> conf_{};
    service_for_ipc_session_test service_{};
    std::unique_ptr<tateyama::endpoint::ipc::bootstrap::ipc_worker> worker_{};
    std::shared_ptr<session::resource::bridge> session_bridge_{};
    std::unique_ptr<ipc_client> client_{};

    bool wait_for_termination(std::chrono::milliseconds timeout) {
        auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (worker_->is_terminated()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return worker_->is_terminated();
    }
    // In case the worker does not terminate, let it terminate by the disconnection of the client,
    // so that TearDown() does not hang.
    void ensure_termination() {
        if (!worker_->is_terminated()) {
            client_->disconnect();
        }
    }

    static constexpr std::size_t my_session_id_before_handshake = session_id;
};

// tgctl shutdown (forceful) must terminate the worker waiting for the handshake
TEST_F(ipc_session_before_handshake_test, forceful_shutdown) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(worker_->is_terminated());

    worker_->terminate(tateyama::session::shutdown_request_type::forceful);
    EXPECT_TRUE(wait_for_termination(std::chrono::milliseconds(1000)));
    ensure_termination();
}

// tgctl shutdown (graceful) must terminate the worker waiting for the handshake
TEST_F(ipc_session_before_handshake_test, graceful_shutdown) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(worker_->is_terminated());

    worker_->terminate(tateyama::session::shutdown_request_type::graceful);
    EXPECT_TRUE(wait_for_termination(std::chrono::milliseconds(1000)));
    ensure_termination();
}

// the worker waiting for the handshake must terminate when the expiration time is over
TEST_F(ipc_session_before_handshake_test, expiration_time_over) {
    // refresh_timeout cannot be shorter than 120 seconds, so set the expiration time directly
    auto context = session_bridge_->sessions_core().sessions().find_session(my_session_id_before_handshake);
    ASSERT_TRUE(context);
    context->expiration_time(tateyama::session::session_context::expiration_time_type::clock::now() - std::chrono::seconds(1));

    // the expiration is checked at a timeout of peep() (every 2 seconds), and the worker terminates at the next one
    EXPECT_TRUE(wait_for_termination(std::chrono::milliseconds(6000)));
    ensure_termination();
}

} // namespace tateyama::endpoint::ipc
