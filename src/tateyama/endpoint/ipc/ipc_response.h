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

#include <set>
#include <string_view>
#include <mutex>
#include <atomic>
#include <functional>
#include <thread>

#include "tateyama/endpoint/common/response.h"
#include "tateyama/endpoint/common/pointer_comp.h"
#include "server_wires.h"
#include "ipc_request.h"

namespace tateyama::endpoint::ipc {

constexpr static tateyama::common::wire::response_header::msg_type RESPONSE_BODY = 1;
constexpr static tateyama::common::wire::response_header::msg_type RESPONSE_BODYHEAD = 2;
constexpr static tateyama::common::wire::response_header::msg_type RESPONSE_CODE = 3;

class ipc_data_channel;
class ipc_response;

/**
 * @brief writer object for ipc_endpoint
 */
class alignas(64) ipc_writer : public tateyama::api::server::writer {
    friend ipc_data_channel;

public:
    /**
     * @brief Create a writer object that writes to the given result set wire.
     * @param wire the result set wire to be written by this writer
     */
    explicit ipc_writer(server_wire_container::unq_p_resultset_wire_conteiner wire)
        : resultset_wire_(std::move(wire)) {}

    tateyama::status write(char const* data, std::size_t length) override;

    tateyama::status commit() override;

private:
    server_wire_container::unq_p_resultset_wire_conteiner resultset_wire_;
    std::atomic_bool released_{};

    void release() {
        released_.store(true);
        resultset_wire_->release(std::move(resultset_wire_));
    }
};

/**
 * @brief data_channel object for ipc_endpoint
 */
class alignas(64) ipc_data_channel : public tateyama::api::server::data_channel {
    friend ipc_response;

public:
    /**
     * @brief Create a data channel object using the given result set wires.
     * @param resultset_wires the result set wires used by this data channel
     * @param gc the garbage collector to which the result set wires are handed over at shutdown
     */
    explicit ipc_data_channel(server_wire_container::unq_p_resultset_wires_conteiner resultset_wires, garbage_collector& gc)
        : resultset_wires_(std::move(resultset_wires)), garbage_collector_(gc) {
    }

    ~ipc_data_channel() override {
        shutdown(false);
    }

    ipc_data_channel(ipc_data_channel const&) = delete;
    ipc_data_channel(ipc_data_channel&&) = delete;
    ipc_data_channel& operator = (ipc_data_channel const&) = delete;
    ipc_data_channel& operator = (ipc_data_channel&&) = delete;

    tateyama::status acquire(std::shared_ptr<tateyama::api::server::writer>& wrt) override;

    tateyama::status release(tateyama::api::server::writer& wrt) override;

private:
    server_wire_container::unq_p_resultset_wires_conteiner resultset_wires_;
    garbage_collector& garbage_collector_;

    std::set<std::shared_ptr<ipc_writer>, tateyama::endpoint::common::pointer_comp<ipc_writer>> data_writers_{};
    mutable std::mutex mutex_{};

    /**
     * @brief release the writers and hand over the result set to the garbage collector
     * @param force_close true to mark the result set closed beforehand, used when the request has been canceled
     */
    void shutdown(bool force_close);
};

/**
 * @brief response object for ipc_endpoint
 */
class alignas(64) ipc_response : public tateyama::endpoint::common::response {
    friend ipc_data_channel;

public:
  /**
   * @brief Create a response object for the request.
   * @param server_wire the server wire container of the session
   * @param index the slot index of the corresponding request
   * @param clean_up the function called after the response (body or error) has been sent
   * @param conf the endpoint configuration
   * @param worker the id of the worker thread; writes to the response wire from other threads are done as blockable
   */
  ipc_response(server_wire_container& server_wire,
               std::size_t index,
               std::function<void(void)> clean_up,
               const tateyama::endpoint::common::configuration& conf,
               std::thread::id worker);

    ~ipc_response() override {
        data_channel_.reset();
    }

    /**
     * @brief Copy and move constructers are delete.
     */
    ipc_response(ipc_response const&) = delete;
    ipc_response(ipc_response&&) = delete;
    ipc_response& operator = (ipc_response const&) = delete;
    ipc_response& operator = (ipc_response&&) = delete;

    tateyama::status body(std::string_view body) override;

    tateyama::status body_head(std::string_view body_head) override;

    void error(proto::diagnostics::Record const& record) override;

    tateyama::status acquire_channel(std::string_view name, std::shared_ptr<tateyama::api::server::data_channel>& ch, std::size_t max_writer_count) override;

    tateyama::status release_channel(tateyama::api::server::data_channel& ch) override;

private:
    server_wire_container& server_wire_;
    garbage_collector& garbage_collector_;
    const std::function<void(void)> clean_up_;
    const std::thread::id worker_;

    void server_diagnostics(std::string_view diagnostic_record);
};

}  // tateyama::common::wire
