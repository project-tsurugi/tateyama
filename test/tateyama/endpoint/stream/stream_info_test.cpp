/*
 * Copyright 2018-2023 Project Tsurugi.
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

#include <iostream>

#include "tateyama/endpoint/stream/bootstrap/stream_worker.h"
#include "tateyama/endpoint/header_utils.h"
#include "tateyama/configuration/resource/database_info_impl.h"
#include "stream_client.h"

#include "tateyama/test_utils/test.h"

static constexpr std::string_view label = "label_fot_test";
static constexpr std::string_view application_name = "application_name_fot_test";
static constexpr std::size_t my_session_id_ = 1234;
static constexpr std::string_view request_test_message = "abcdefgh";
static constexpr std::string_view response_test_message = "opqrstuvwxyz";
static constexpr std::size_t service_id_of_info_service = 122;

namespace tateyama::endpoint::stream {

class info_service_for_test : public tateyama::framework::routing_service {
public:
    bool setup(tateyama::framework::environment&) override { return true; }
    bool start(tateyama::framework::environment&) override { return true; }
    bool shutdown(tateyama::framework::environment&) override { return true; }
    std::string_view label() const noexcept override { return __func__; }

    id_type id() const noexcept override { return service_id_of_info_service; }
    bool operator ()(std::shared_ptr<tateyama::api::server::request> req,
                     std::shared_ptr<tateyama::api::server::response> res) override {
        req_ = req;
        res->body(response_test_message);
        return true;
    }

    std::shared_ptr<tateyama::api::server::request> request() {
        return req_;
    }

private:
    std::shared_ptr<tateyama::api::server::request> req_{};
};

class stream_listener_for_info_test {
public:
    stream_listener_for_info_test(info_service_for_test& service, tateyama::framework::environment& env) : service_(service), conf_(tateyama::endpoint::common::connection_type::stream, env) {
    }
    void operator()() {
        while (true) {
            std::unique_ptr<stream_socket> stream{};
            stream = connection_socket_.accept();
            if (stream != nullptr) {
                worker_ = std::make_unique<tateyama::endpoint::stream::bootstrap::stream_worker>(service_, conf_, my_session_id_, std::move(stream), false);
                worker_->invoke([&]{
                    worker_->run();
                    worker_->delete_hook();
                });
            } else {  // connect via pipe (request_terminate)
                break;
            }
        }
    }
    void terminate() {
        connection_socket_.request_terminate();
    }

    void wait_worker_termination() {
        while (!worker_->is_terminated());
    }

private:
    info_service_for_test& service_;
    tateyama::endpoint::common::configuration conf_;
    connection_socket connection_socket_{tateyama::api::endpoint::stream::stream_client::PORT_FOR_TEST};
    std::unique_ptr<tateyama::endpoint::stream::bootstrap::stream_worker> worker_{};
};
}


namespace tateyama::api::endpoint::stream {

class stream_info_test : public tateyama::test_utils::Test {
    void SetUp() override {
        set_database_info(&database_info_);
        listener_ = std::make_unique<tateyama::endpoint::stream::stream_listener_for_info_test>(service_, test_environment_);
        thread_ = std::thread(std::ref(*listener_));
    }

    void TearDown() override {
        listener_->terminate();
        listener_->wait_worker_termination();
        thread_.join();
    }

public:
    tateyama::endpoint::stream::info_service_for_test service_{};
    tateyama::configuration::resource::database_info_impl database_info_{"stream_info_test", "iid-stream-info-test"};
    std::unique_ptr<tateyama::endpoint::stream::stream_listener_for_info_test> listener_{};
    std::thread thread_{};
};

TEST_F(stream_info_test, basic) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    try {
        // client part
        tateyama::proto::endpoint::request::ClientInformation cci{};
        cci.set_connection_label(std::string(label));
        cci.set_application_name(std::string(application_name));
        tateyama::proto::endpoint::request::Credential cred{};
        // FIXME handle userName when a credential specification is fixed.
        cci.set_allocated_credential(&cred);
        tateyama::proto::endpoint::request::Handshake hs{};
        hs.set_allocated_client_information(&cci);
        auto client = std::make_unique<stream_client>(hs);
        client->send(service_id_of_info_service, request_test_message);  // we do not care service_id nor request message here
        (void)cci.release_credential();
        (void)hs.release_client_information();

        // client  part
        client->receive();

        // server part
        std::shared_ptr<tateyama::api::server::request> request = service_.request();
        auto now = std::chrono::system_clock::now();

        // test for database_info
        auto& di = request->database_info();
        EXPECT_EQ(di.name(), "stream_info_test");
        auto d_start = di.start_at();
        auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(now - d_start).count();
        EXPECT_TRUE(diff >= 500);
        EXPECT_TRUE(diff < 1500);

        // test for session_info
        auto& si = request->session_info();
        EXPECT_EQ(si.label(), label);
        EXPECT_EQ(si.application_name(), application_name);
        EXPECT_EQ(si.id(), my_session_id_);
        EXPECT_EQ(si.connection_type_name(), "tcp");
        EXPECT_EQ(std::string(si.connection_information()).substr(0, 10), "127.0.0.1:");
        auto s_start = si.start_at();
        EXPECT_TRUE(std::chrono::duration_cast<std::chrono::milliseconds>(now - s_start).count() < 500);

        client->close();
        listener_->wait_worker_termination();
        listener_->terminate();
    } catch (std::runtime_error &ex) {
        std::cout << ex.what() << std::endl;
        FAIL();
    }
}

}
