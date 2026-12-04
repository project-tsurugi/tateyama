/*
 * Copyright 2018-2025 Project Tsurugi.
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
    explicit ipc_writer(server_wire_container::unq_p_resultset_wire_conteiner wire);

    /**
     * @brief Write data to the result set wire.
     * @param data the pointer to the data to be written
     * @param length the length of the data in bytes
     * @return status::ok if the data is written
     * @return status::unknown if this writer has already been released or writing fails
     */
    tateyama::status write(char const* data, std::size_t length) override;

    /**
     * @brief Flush the data written so far to the result set wire.
     * @return status::ok if the data is flushed
     * @return status::unknown if this writer has already been released
     */
    tateyama::status commit() override;

private:
    server_wire_container::unq_p_resultset_wire_conteiner resultset_wire_;
    std::atomic_bool released_{};

    void release();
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
    explicit ipc_data_channel(server_wire_container::unq_p_resultset_wires_conteiner resultset_wires, garbage_collector& gc);

    /**
     * @brief Release the remaining writers and hand over the result set wires to the garbage collector, if not done yet.
     */
    ~ipc_data_channel() override;

    ipc_data_channel(ipc_data_channel const&) = delete;
    ipc_data_channel(ipc_data_channel&&) = delete;
    ipc_data_channel& operator = (ipc_data_channel const&) = delete;
    ipc_data_channel& operator = (ipc_data_channel&&) = delete;

    /**
     * @brief Acquire a new writer that writes to a result set wire acquired from the result set wires.
     * @param wrt the output parameter to store the acquired writer, set to nullptr on failure
     * @return status::ok if a writer is acquired
     * @return status::unknown if a writer cannot be acquired, e.g. when more than the declared number of writers are requested
     */
    tateyama::status acquire(std::shared_ptr<tateyama::api::server::writer>& wrt) override;

    /**
     * @brief Release the writer acquired from this data channel.
     * @param wrt the writer to be released
     * @return status::ok if the writer is released
     * @return status::unknown if the writer is not one held by this data channel
     */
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

    /**
     * @brief Release the data channel held by this object.
     */
    ~ipc_response() override;

    /**
     * @brief Copy and move constructers are delete.
     */
    ipc_response(ipc_response const&) = delete;
    ipc_response(ipc_response&&) = delete;
    ipc_response& operator = (ipc_response const&) = delete;
    ipc_response& operator = (ipc_response&&) = delete;

    /**
     * @brief Send the response body to the client and complete the response.
     * @details Shuts down the data channel if it remains, and calls the clean_up function after sending.
     * @param body the response body
     * @return status::ok if the body is sent
     * @return status::unknown if the response has already been completed or the response message cannot be formatted
     */
    tateyama::status body(std::string_view body) override;

    /**
     * @brief Send the response body head to the client.
     * @param body_head the response body head
     * @return status::ok if the body head is sent
     * @return status::unknown if the corresponding request has been canceled or the response message cannot be formatted
     */
    tateyama::status body_head(std::string_view body_head) override;

    /**
     * @brief Send the diagnostics record to the client as an error response and complete the response.
     * @details Shuts down the data channel if it remains, and calls the clean_up function after sending.
     * Does nothing but output an error log if the response has already been completed.
     * @param record the diagnostics record to be sent
     */
    void error(proto::diagnostics::Record const& record) override;

    /**
     * @brief Acquire a data channel backed by newly created result set wires.
     * @param name the name of the result set wires
     * @param ch the output parameter to store the acquired data channel
     * @param max_writer_count the maximum number of writers of the data channel, which must not exceed UINT8_MAX + 1
     * @return status::ok if a data channel is acquired
     * @return status::unknown if the response has already been completed, max_writer_count is too large,
     * or the result set wires cannot be created (e.g. running out of shared memory)
     */
    tateyama::status acquire_channel(std::string_view name, std::shared_ptr<tateyama::api::server::data_channel>& ch, std::size_t max_writer_count) override;

    /**
     * @brief Release the data channel acquired by acquire_channel().
     * @details Releases its writers and hands over the result set wires to the garbage collector.
     * @param ch the data channel to be released
     * @return status::ok if the data channel is released
     * @return status::unknown if ch is not the data channel held by this object
     */
    tateyama::status release_channel(tateyama::api::server::data_channel& ch) override;

private:
    server_wire_container& server_wire_;
    garbage_collector& garbage_collector_;
    const std::function<void(void)> clean_up_;
    const std::thread::id worker_;

    void server_diagnostics(std::string_view diagnostic_record);
};

}  // tateyama::common::wire
