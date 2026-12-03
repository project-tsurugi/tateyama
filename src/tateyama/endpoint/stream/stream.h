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

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#include <cstdlib>
#include <sys/poll.h>
#include <memory>
#include <string_view>
#include <stdexcept>
#include <vector>
#include <iterator>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <queue>
#include <chrono>
#include <functional>
#include <arpa/inet.h>


#include <glog/logging.h>

#include <tateyama/logging.h>
#include "tateyama/logging_helper.h"

namespace tateyama::endpoint::stream {

class connection_socket;
class stream_data_channel;
class connection_socket;

class stream_socket
{
    static constexpr unsigned char REQUEST_SESSION_HELLO = 1;      // for backward compatibility
    static constexpr unsigned char REQUEST_SESSION_PAYLOAD = 2;
    static constexpr unsigned char REQUEST_RESULT_SET_BYE_OK = 3;
    static constexpr unsigned char REQUEST_SESSION_BYE = 4;
    static constexpr unsigned char REQUEST_ALIVE_CHECK = 5;

    static constexpr unsigned char RESPONSE_SESSION_PAYLOAD = 1;
    static constexpr unsigned char RESPONSE_RESULT_SET_PAYLOAD = 2;
    static constexpr unsigned char RESPONSE_SESSION_HELLO_OK = 3;  // for backward compatibility
    // 4 is nolonger used
    static constexpr unsigned char RESPONSE_RESULT_SET_HELLO = 5;
    static constexpr unsigned char RESPONSE_RESULT_SET_BYE = 6;
    static constexpr unsigned char RESPONSE_SESSION_BODYHEAD = 7;
    static constexpr unsigned char RESPONSE_SESSION_BYE_OK = 8;

    static constexpr unsigned int SLOT_SIZE = 16;

    class recv_entry {
    public:
        recv_entry(unsigned char info, std::uint16_t slot, std::string payload);
        [[nodiscard]] unsigned char info() const;
        [[nodiscard]] std::uint16_t slot() const;
        [[nodiscard]] std::string payload() const;
    private:
        unsigned char info_;
        std::uint16_t slot_;
        std::string payload_;
    };

    enum class sending_status : std::uint8_t {
        sending = 0,
        closed,
        finished,
    };

public:
    enum class await_result : std::uint32_t {
        /**
         * @brief received a request message.
         */
        payload = 0U,

        /**
         * @brief timeout occurred while waiting for a request message.
         */
        timeout,

        /**
         * @brief the socket has been closed by the client, means client has requested shutdown this session.
         */
        socket_closed,

        /**
         * @brief the client has sent a request of session close.
         */
        termination_request,

        /**
         * @brief the message received is in an illegal format.
         */
        illegal_message,
    };

    explicit stream_socket(int socket, std::string_view info, connection_socket* envelope);
    ~stream_socket();

    stream_socket(stream_socket const& other) = delete;
    stream_socket& operator=(stream_socket const& other) = delete;
    stream_socket(stream_socket&& other) noexcept = delete;
    stream_socket& operator=(stream_socket&& other) noexcept = delete;

    [[nodiscard]] await_result await(std::uint16_t& slot, std::string& payload);

    void send(std::uint16_t slot, std::string_view payload, bool body);
    void send_result_set_hello(std::uint16_t slot, std::string_view name);
    void send_result_set_bye(std::uint16_t slot);
    void send_session_bye_ok();

    void send(std::uint16_t slot, unsigned char writer, std::string_view payload);
    void send_result_set_delimiter(std::uint16_t slot, unsigned char writer) const;

    void close();

    void change_slot_size(std::size_t index);

    [[nodiscard]] std::string_view connection_info() const;

    [[nodiscard]] bool is_sending(std::uint16_t slot) const;

private:
    int socket_;
    static constexpr std::size_t N_FDS = 1;
    static constexpr int TIMEOUT_MS = 2000;  // 2000(mS)
    struct pollfd fds_[N_FDS]{};  // NOLINT

    bool session_closed_{false};
    bool socket_closed_{false};
    std::vector<sending_status> sending_{};
    std::size_t slot_size_{SLOT_SIZE};
    std::string connection_info_{};
    std::mutex mutex_{};
    std::mutex slot_mutex_{};
    connection_socket* envelope_;

    await_result await(unsigned char& info, std::uint16_t& slot, std::string& payload);
    std::size_t strip(char c);

    [[nodiscard]] bool recv(std::string& payload);
    [[nodiscard]] bool recv(char* to, std::size_t size);

    void send_response(unsigned char info, std::uint16_t slot, std::string_view payload, bool force = false);
    void send_payload(std::string_view payload, bool msg_more = false) const;

    void release_slot(unsigned int slot);
};

// implements connect operation
// one object per one stream endpoint
class connection_socket
{
    static constexpr std::size_t default_socket_limit = 16384;

public:
    /**
     * @brief Construct a new object.
     */
    connection_socket() = delete;
    connection_socket(std::uint32_t port, std::size_t timeout, std::size_t socket_limit);
    connection_socket(std::uint32_t port, std::size_t timeout);
    explicit connection_socket(std::uint32_t port);  // for tests
    ~connection_socket() = default;

    /**
     * @brief Copy and move constructers are deleted.
     */
    connection_socket(connection_socket const&) = delete;
    connection_socket(connection_socket&&) = delete;
    connection_socket& operator = (connection_socket const&) = delete;
    connection_socket& operator = (connection_socket&&) = delete;

    std::unique_ptr<stream_socket> accept(const std::function<void(void)>& cleanup = [](){} );

    void request_terminate();

    void close() const;

private:
    int socket_;
    int pair_[2]{};  // NOLINT
    fd_set fds_{};

    std::size_t socket_limit_;
    std::atomic_uint64_t num_open_{0};
    std::mutex num_mutex_{};
    std::condition_variable num_condition_{};
    std::size_t timeout_;

    friend class stream_socket;

    [[nodiscard]] bool is_socket_available();
    bool wait_socket_available();
    void notify_of_close();
};

}
