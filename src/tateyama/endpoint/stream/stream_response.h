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
#include <condition_variable>
#include <atomic>

#include "tateyama/endpoint/common/response.h"
#include "tateyama/endpoint/common/pointer_comp.h"
#include "stream.h"

namespace tateyama::endpoint::stream {

class stream_socket;
class stream_request;
class stream_response;
class stream_data_channel;

/**
 * @brief writer object for stream_endpoint
 */
class alignas(64) stream_writer : public tateyama::api::server::writer {
    friend stream_data_channel;

public:
    /**
     * @brief Construct a new object.
     * @param stream the stream_socket used to send data
     * @param slot the slot number of the result set
     * @param writer_id the writer id
     */
    explicit stream_writer(stream_socket& stream, std::uint16_t slot, unsigned char writer_id);
    /**
     * @brief Append data to the internal buffer.
     * @details The data is discarded if the client has already closed the result set.
     * @param data the pointer to the data
     * @param length the length of the data
     * @return status::ok
     */
    tateyama::status write(char const* data, std::size_t length) override;
    /**
     * @brief Send the buffered data to the client and clear the buffer.
     * @details Only a delimiter is sent if the buffer is empty. Nothing is sent
     * if the client has already closed the result set.
     * @return status::ok
     */
    tateyama::status commit() override;

private:
    stream_socket& stream_;
    std::uint16_t slot_;
    unsigned char writer_id_;
    std::vector<char> buffer_{};
    /**
     * @brief Buffer size for storing stream data.
     *
     * This constant defines the buffer size of 64KB used for temporary storage
     * of stream data before sending it.
     */
    static constexpr std::size_t buffer_size = 65536;
};

/**
 * @brief data_channel object for stream_endpoint
 */
class alignas(64) stream_data_channel : public tateyama::api::server::data_channel {
    friend stream_response;

public:
    stream_data_channel() = delete;
    /**
     * @brief Construct a new object.
     * @param stream the stream_socket used to send data
     * @param slot the slot number of the result set
     */
    explicit stream_data_channel(stream_socket& stream, unsigned int slot);
    /**
     * @brief Create a new stream_writer with the next writer id and register it in this channel.
     * @param wrt the acquired writer, or nullptr on failure
     * @return status::ok if successful, status::unknown otherwise
     */
    tateyama::status acquire(std::shared_ptr<tateyama::api::server::writer>& wrt) override;
    /**
     * @brief Remove the writer from this channel.
     * @param wrt the writer to be released
     * @return status::ok if successful, status::unknown if the writer does not belong to this channel
     */
    tateyama::status release(tateyama::api::server::writer& wrt) override;
    /**
     * @brief Return the slot number of this channel.
     * @return the slot number
     */
    [[nodiscard]] unsigned int get_slot() const;

private:
    stream_socket& stream_;
    std::set<std::shared_ptr<stream_writer>, tateyama::endpoint::common::pointer_comp<stream_writer>> data_writers_{};
    std::mutex mutex_{};
    unsigned int slot_;
    std::atomic_char writer_id_{};

    void shutdown();
};

/**
 * @brief response object for stream_endpoint
 */
class alignas(64) stream_response : public tateyama::endpoint::common::response {
    friend stream_data_channel;

public:
    /**
     * @brief Construct a new object.
     * @param stream the stream_socket used to send the response
     * @param index the slot number of the response
     * @param clean_up the function called when the response is completed by body() or error()
     * @param conf the endpoint configuration
     */
    stream_response(stream_socket& stream,
                    std::uint16_t index,
                    std::function<void(void)> clean_up,
                    const tateyama::endpoint::common::configuration& conf);

    /**
     * @brief Send the response body with the framework header and complete the response.
     * @details Shuts down the data channel if it remains, then calls the clean up function.
     * @param body the response body
     * @return status::ok if successful, status::unknown if the response is already completed
     * or the header cannot be formatted
     */
    tateyama::status body(std::string_view body) override;
    /**
     * @brief Send the response body head with the framework header.
     * @param body_head the response body head
     * @return status::ok if successful, status::unknown if the header cannot be formatted
     */
    tateyama::status body_head(std::string_view body_head) override;
    /**
     * @brief Send the diagnostics record as a server diagnostics message and complete the response.
     * @details Shuts down the data channel if it remains, then calls the clean up function.
     * Only an error is logged if the response is already completed.
     * @param record the diagnostics record
     */
    void error(proto::diagnostics::Record const& record) override;
    /**
     * @brief Create a stream_data_channel for this slot and send RESPONSE_RESULT_SET_HELLO to the client.
     * @param name the name of the result set
     * @param ch the acquired data channel, or nullptr on failure
     * @param max_writer_count the maximum number of writers, which must not exceed 256
     * @return status::ok if successful, status::unknown otherwise
     */
    tateyama::status acquire_channel(std::string_view name, std::shared_ptr<tateyama::api::server::data_channel>& ch, std::size_t max_writer_count) override;
    /**
     * @brief Release the data channel and send RESPONSE_RESULT_SET_BYE to the client.
     * @param ch the data channel to be released
     * @return status::ok if successful, status::unknown if ch is not the channel of this response
     */
    tateyama::status release_channel(tateyama::api::server::data_channel& ch) override;

private:
    stream_socket& stream_;
    const std::function<void(void)> clean_up_;

    void server_diagnostics(std::string_view diagnostic_record);
};

}
