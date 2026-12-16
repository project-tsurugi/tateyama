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
        /**
         * @brief Construct a new object holding a received message.
         * @param info the message type
         * @param slot the slot number of the message
         * @param payload the payload of the message
         */
        recv_entry(unsigned char info, std::uint16_t slot, std::string payload)
            : info_(info), slot_(slot), payload_(std::move(payload)) {
        }

        /**
         * @brief Return the message type.
         * @return the message type
         */
        [[nodiscard]] unsigned char info() const {
            return info_;
        }

        /**
         * @brief Return the slot number.
         * @return the slot number
         */
        [[nodiscard]] std::uint16_t slot() const {
            return slot_;
        }

        /**
         * @brief Return a copy of the payload.
         * @return the payload
         */
        [[nodiscard]] std::string payload() const {
            return payload_;
        }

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

    /**
     * @brief Construct a new object for an accepted connection.
     * @details Sets TCP_NODELAY on the socket, allocates the initial slots,
     * and increments the number of open sockets counted by the envelope.
     * @param socket the file descriptor of the accepted socket
     * @param info the connection information (address:port of the client)
     * @param envelope the connection_socket that accepted this connection
     */
    explicit stream_socket(int socket, std::string_view info, connection_socket* envelope);

    /**
     * @brief Destruct the object.
     * @details Closes the socket, decrements the number of open sockets counted by the envelope,
     * and notifies the envelope of the close.
     */
    ~stream_socket();

    stream_socket(stream_socket const& other) = delete;
    stream_socket& operator=(stream_socket const& other) = delete;
    stream_socket(stream_socket&& other) noexcept = delete;
    stream_socket& operator=(stream_socket&& other) noexcept = delete;

    /**
     * @brief Wait for a request message from the client.
     * @details Polls the socket with a timeout of TIMEOUT_MS. Result set bye-ok, alive check and
     * session hello messages are handled internally and waiting continues.
     * An unknown message type closes the socket.
     * @param slot the slot number of the received message
     * @param payload the payload of the received message
     * @return the result of waiting (payload, timeout, socket_closed, termination_request or illegal_message)
     * @throws std::runtime_error if poll() fails
     */
    [[nodiscard]] await_result await(std::uint16_t& slot, std::string& payload) {
        unsigned char info{};
        return await(info, slot, payload);
    }

    /**
     * @brief Send a session response message to the client.
     * @details Nothing is sent if the session has already been closed by the client.
     * @param slot the slot number of the response
     * @param payload the response message
     * @param body true to send it as RESPONSE_SESSION_PAYLOAD, false as RESPONSE_SESSION_BODYHEAD
     */
    void send(std::uint16_t slot, std::string_view payload, bool body);

    /**
     * @brief Mark the slot as sending and send RESPONSE_RESULT_SET_HELLO to the client.
     * @param slot the slot number of the result set
     * @param name the name of the result set
     */
    void send_result_set_hello(std::uint16_t slot, std::string_view name);

    /**
     * @brief Send RESPONSE_RESULT_SET_BYE to the client.
     * @param slot the slot number of the result set
     */
    void send_result_set_bye(std::uint16_t slot) {  // for RESPONSE_RESULT_SET_BYE
        VLOG_LP(log_trace) << "<-- RESPONSE_RESULT_SET_BYE " << static_cast<std::uint32_t>(slot);
        send_response(RESPONSE_RESULT_SET_BYE, slot, "");
    }

    /**
     * @brief Send RESPONSE_SESSION_BYE_OK to the client, even after the session has been closed.
     */
    void send_session_bye_ok() {  // for RESPONSE_SESSION_BYE_OK
        VLOG_LP(log_trace) << "<-- RESPONSE_SESSION_BYE_OK ";
        send_response(RESPONSE_SESSION_BYE_OK, 0, "", true);
    }

    /**
     * @brief Send a result set data message (RESPONSE_RESULT_SET_PAYLOAD) followed by a delimiter.
     * @details If the slot is not sending, nothing is sent, except that if the client has closed
     * the result set, a delimiter and RESPONSE_RESULT_SET_BYE are sent and the slot is marked finished.
     * Nothing is sent if the session has already been closed. If payload is empty, only the delimiter is sent.
     * @param slot the slot number of the result set
     * @param writer the writer id
     * @param payload the result set data
     */
    void send(std::uint16_t slot, unsigned char writer, std::string_view payload);

    /**
     * @brief Send a RESPONSE_RESULT_SET_PAYLOAD message with zero length payload, used as a delimiter.
     * @param slot the slot number of the result set
     * @param writer the writer id
     */
    void send_result_set_delimiter(std::uint16_t slot, unsigned char writer) const;

    /**
     * @brief Close the socket if it has not been closed yet.
     */
    void close();

    /**
     * @brief Enlarge the number of slots so that the given index is available.
     * @details Does nothing if the current number of slots is already larger than index.
     * @param index the slot index that must be available
     */
    void change_slot_size(std::size_t index);

    /**
     * @brief Return the connection information given at construction.
     * @return the connection information (address:port of the client)
     */
    [[nodiscard]] std::string_view connection_info() const {
        return connection_info_;
    }

    /**
     * @brief Return whether the result set of the slot is being sent.
     * @param slot the slot number
     * @return true if the slot is in sending status, false if the client has closed it or it has finished
     */
    [[nodiscard]] bool is_sending(std::uint16_t slot) const {
        std::unique_lock<std::mutex> lock(slot_mutex_);
        return sending_.at(slot) == sending_status::sending;
    }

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
    mutable std::mutex slot_mutex_{};  // guards sending_, which change_slot_size() may reallocate
    connection_socket* envelope_;

    await_result await(unsigned char& info, std::uint16_t& slot, std::string& payload);
    std::size_t strip(char c) {
        return (static_cast<std::uint32_t>(c) & 0xff);  // NOLINT
    }

    [[nodiscard]] bool recv(std::string& payload);
    [[nodiscard]] bool recv(char* to, std::size_t size);

    void send_response(unsigned char info, std::uint16_t slot, std::string_view payload, bool force = false);
    void send_payload(std::string_view payload, bool msg_more = false) const;
    /**
     * @brief send all the given data to the socket, resending the rest on a partial send or an interruption by a signal
     * @return true if all the data has been sent, false on an error
     */
    bool send_all(const void* data, std::size_t length, int flags) const;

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
    /**
     * @brief Construct a new object listening on the given port.
     * @details Creates a pipe for termination requests, and creates, binds and listens on a TCP socket.
     * @param port the port number to listen on
     * @param timeout the timeout of select() in accept() in milliseconds
     * @param socket_limit the maximum number of open stream_sockets above which new connections are not accepted
     * @throws std::runtime_error if the pipe cannot be created or bind() fails
     */

    connection_socket(std::uint32_t port, std::size_t timeout, std::size_t socket_limit);
    /**
     * @brief Construct a new object listening on the given port with the default socket limit.
     * @param port the port number to listen on
     * @param timeout the timeout of select() in accept() in milliseconds
     * @throws std::runtime_error if the pipe cannot be created or bind() fails
     */

    connection_socket(std::uint32_t port, std::size_t timeout)
        : connection_socket(port, timeout, default_socket_limit) {}
    /**
     * @brief Construct a new object listening on the given port with a 1000 ms timeout and the default socket limit.
     * @param port the port number to listen on
     * @throws std::runtime_error if the pipe cannot be created or bind() fails
     */
    explicit connection_socket(std::uint32_t port)
        : connection_socket(port, 1000, default_socket_limit) {}  // for tests

    /**
     * @brief Destruct the object, closing the listening socket (unless closed by close()) and the pipe.
     */
    ~connection_socket() {
                                                         close();
                                                         ::close(pair_[0]);
                                                         ::close(pair_[1]);
                                                     }

    /**
     * @brief Copy and move constructers are deleted.
     */
    connection_socket(connection_socket const&) = delete;
    connection_socket(connection_socket&&) = delete;
    connection_socket& operator = (connection_socket const&) = delete;
    connection_socket& operator = (connection_socket&&) = delete;

    /**
     * @brief Wait for a connection request or a termination request.
     * @details Blocks until a client connects or request_terminate() is called. While the number of
     * open sockets reaches the limit, connection requests are not accepted.
     * @param cleanup the function called at the start and at each select() timeout
     * @return the stream_socket of the accepted connection, or nullptr if termination is requested
     * @throws std::runtime_error if accept(), select() or reading the pipe fails
     */
    std::unique_ptr<stream_socket> accept(const std::function<void(void)>& cleanup = [](){} );

    /**
     * @brief Request termination of accept() by writing to the pipe.
     */
    void request_terminate() {
        if (write(pair_[1], "q", 1) <= 0) {
            LOG_LP(ERROR) << "fail to request terminate";
        }
    }

    /**
     * @brief Close the listening socket.
     */
    void close() const;

private:
    int socket_;
    int pair_[2]{};  // NOLINT
    mutable bool socket_closed_{};
    fd_set fds_{};

    std::size_t socket_limit_;
    std::atomic_uint64_t num_open_{0};
    std::mutex num_mutex_{};
    std::condition_variable num_condition_{};
    std::size_t timeout_;

    friend class stream_socket;

    [[nodiscard]] bool is_socket_available() {
        return num_open_.load() < socket_limit_;
    }
    bool wait_socket_available() {
        std::unique_lock<std::mutex> lock(num_mutex_);
        return num_condition_.wait_for(lock, std::chrono::seconds(5), [this](){ return is_socket_available(); });
    }
    void notify_of_close() {
        std::unique_lock<std::mutex> lock(num_mutex_);
        num_condition_.notify_one();
    }
};

}
