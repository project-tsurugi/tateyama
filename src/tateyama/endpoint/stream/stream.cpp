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
#include <cerrno>
#include <iostream>

#include "stream.h"
#include "stream_response.h"

namespace tateyama::endpoint::stream {

stream_socket::stream_socket(int socket, std::string_view info, connection_socket* envelope)
    : socket_(socket), connection_info_(info), envelope_(envelope) {
    const int enable = 1;
    if (setsockopt(socket, SOL_TCP, TCP_NODELAY, &enable, sizeof(enable)) < 0) {
        LOG_LP(ERROR) << "setsockopt() fail";
    }
    sending_.resize(slot_size_);
    envelope_->num_open_.fetch_add(1);
}

stream_socket::~stream_socket() {
    close();
    envelope_->num_open_.fetch_sub(1);
    envelope_->notify_of_close();
}

};

namespace tateyama::endpoint::stream {

stream_socket::recv_entry::recv_entry(unsigned char info, std::uint16_t slot, std::string payload)
    : info_(info), slot_(slot), payload_(std::move(payload)) {
}

unsigned char stream_socket::recv_entry::info() const {
    return info_;
}

std::uint16_t stream_socket::recv_entry::slot() const {
    return slot_;
}

std::string stream_socket::recv_entry::payload() const {
    return payload_;
}

stream_socket::await_result stream_socket::await(std::uint16_t& slot, std::string& payload) {
    unsigned char info{};
    return await(info, slot, payload);
}

void stream_socket::send(std::uint16_t slot, std::string_view payload, bool body) {  // for RESPONSE_SESSION_PAYLOAD
    if (body) {
        VLOG_LP(log_trace) << "<-- RESPONSE_SESSION_PAYLOAD " << static_cast<std::uint32_t>(slot);
        send_response(RESPONSE_SESSION_PAYLOAD, slot, payload);
    } else {
        VLOG_LP(log_trace) << "<-- RESPONSE_SESSION_BODYHEAD " << static_cast<std::uint32_t>(slot);
        send_response(RESPONSE_SESSION_BODYHEAD, slot, payload);
    }
}

void stream_socket::send_result_set_hello(std::uint16_t slot, std::string_view name) {  // for RESPONSE_RESULT_SET_HELLO
    {
        std::unique_lock<std::mutex> lock(slot_mutex_);
        if (sending_.at(slot) != sending_status::sending) {
            sending_.at(slot) = sending_status::sending;
        }
    }
    VLOG_LP(log_trace)  << "<-- RESPONSE_RESULT_SET_HELLO " << static_cast<std::uint32_t>(slot) << ", " << name;
    send_response(RESPONSE_RESULT_SET_HELLO, slot, name);
}

void stream_socket::send_result_set_bye(std::uint16_t slot) {  // for RESPONSE_RESULT_SET_BYE
    VLOG_LP(log_trace) << "<-- RESPONSE_RESULT_SET_BYE " << static_cast<std::uint32_t>(slot);
    send_response(RESPONSE_RESULT_SET_BYE, slot, "");
}

void stream_socket::send_session_bye_ok() {  // for RESPONSE_SESSION_BYE_OK
    VLOG_LP(log_trace) << "<-- RESPONSE_SESSION_BYE_OK ";
    send_response(RESPONSE_SESSION_BYE_OK, 0, "", true);
}

void stream_socket::send(std::uint16_t slot, unsigned char writer, std::string_view payload) { // for RESPONSE_RESULT_SET_PAYLOAD
    bool early_eor{};
    {
        std::unique_lock<std::mutex> lock(slot_mutex_);
        if (auto status = sending_.at(slot); status != sending_status::sending) {
            if (status != sending_status::closed) {
                return;
            }
            sending_.at(slot) = sending_status::finished;
            early_eor = true;
        }
    }
    if (early_eor) {
        VLOG_LP(log_trace) << " == send early eor to the client as client closed the result set " << static_cast<std::uint32_t>(slot) << ", " << static_cast<std::uint32_t>(writer);
        {
            // the delimiter consists of several sends, which must not be interleaved with other messages
            std::unique_lock<std::mutex> lock(mutex_);
            if (session_closed_) {
                return;
            }
            send_result_set_delimiter(slot, writer);
        }
        send_result_set_bye(slot);  // takes mutex_ by itself
        return;
    }
    VLOG_LP(log_trace) << (!payload.empty() ? "<-- RESPONSE_RESULT_SET_PAYLOAD " : "<-- RESPONSE_RESULT_SET_COMMIT ") << static_cast<std::uint32_t>(slot) << ", " << static_cast<std::uint32_t>(writer);
    std::unique_lock<std::mutex> lock(mutex_);
    if (session_closed_) {
        return;
    }
    if (!payload.empty()) {
        char buffer[sizeof(std::uint16_t)];  // NOLINT
        unsigned char info = RESPONSE_RESULT_SET_PAYLOAD;

        send_all(&info, 1, MSG_MORE | MSG_NOSIGNAL);

        buffer[0] = slot & 0xff;  // NOLINT
        buffer[1] = (slot / 0x100) & 0xff;  // NOLINT
        send_all(&buffer[0], sizeof(std::uint16_t), MSG_MORE | MSG_NOSIGNAL);
        send_all(&writer, 1, MSG_MORE | MSG_NOSIGNAL);

        send_payload(payload, true);
    }
    // To preserve compatibility with previous editions
    send_result_set_delimiter(slot, writer);
}

void stream_socket::send_result_set_delimiter(std::uint16_t slot, unsigned char writer) const {  // a support function, assumes caller hold lock
    char buffer[sizeof(std::uint32_t)];  // NOLINT
    unsigned char info = RESPONSE_RESULT_SET_PAYLOAD;

    send_all(&info, 1, MSG_MORE | MSG_NOSIGNAL);

    buffer[0] = slot & 0xff;  // NOLINT
    buffer[1] = (slot / 0x100) & 0xff;  // NOLINT
    send_all(&buffer[0], sizeof(std::uint16_t), MSG_MORE | MSG_NOSIGNAL);
    send_all(&writer, 1, MSG_MORE | MSG_NOSIGNAL);

    buffer[0] = 0;  // NOLINT
    buffer[1] = 0;  // NOLINT
    buffer[2] = 0;  // NOLINT
    buffer[3] = 0;  // NOLINT
    send_all(&buffer[0], sizeof(std::uint32_t), MSG_NOSIGNAL);
}

void stream_socket::close() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!socket_closed_) {
        ::close(socket_);
        socket_closed_ = true;
    }
}

void stream_socket::change_slot_size(std::size_t index) {
    std::unique_lock<std::mutex> lock(slot_mutex_);
    if ((index + 1) > slot_size_) {
        VLOG_LP(log_trace) << "enlarge srot to " << (index + 1);
        slot_size_ = index + 1;
        sending_.resize(slot_size_);
    }
}

std::string_view stream_socket::connection_info() const {
    return connection_info_;
}

bool stream_socket::is_sending(std::uint16_t slot) const {
    std::unique_lock<std::mutex> lock(slot_mutex_);
    return sending_.at(slot) == sending_status::sending;
}

stream_socket::await_result stream_socket::await(unsigned char& info, std::uint16_t& slot, std::string& payload) {
    fds_[0].fd = socket_;               // NOLINT
    fds_[0].events = POLLIN | POLLPRI;  // NOLINT
    fds_[0].revents = 0;                // NOLINT
    while (true) {
        if (auto rv = poll(fds_, N_FDS, TIMEOUT_MS); !(rv > 0)) {  // NOLINT
            if (rv == 0) {
                return await_result::timeout;
            }
            throw std::runtime_error("error in poll");
        }

        if (fds_[0].revents & POLLPRI) {  // NOLINT
            unsigned char buf{};
            if (::recv (socket_, &buf, 1, MSG_OOB) < 0) {
                return await_result::socket_closed;
            }
            return await_result::timeout;
        }
        if (!(fds_[0].revents & POLLIN)) {  // NOLINT
            // without POLLIN, info and slot are not received; do not handle them as a message
            if (fds_[0].revents & (POLLHUP | POLLERR | POLLNVAL)) {  // NOLINT
                VLOG_LP(log_trace) << "socket is closed or in error, revents = " << fds_[0].revents;  // NOLINT
                return await_result::socket_closed;
            }
            continue;
        }
        if (fds_[0].revents & POLLIN) {  // NOLINT
            if (!recv(reinterpret_cast<char*>(&info), 1)) {  // NOLINT
                VLOG_LP(log_trace) << "socket is closed by the client";
                return await_result::socket_closed;
            }

            char buffer[sizeof(std::uint16_t)];  // NOLINT
            if (!recv(&buffer[0], sizeof(std::uint16_t))) {
                    VLOG_LP(log_trace) << "socket is closed by the client abnormally";
                    return await_result::socket_closed;
            }
            slot = (strip(buffer[1]) << 8) | strip(buffer[0]);  // NOLINT
        }
        switch (info) {
        case REQUEST_SESSION_PAYLOAD:
            VLOG_LP(log_trace) << "--> REQUEST_SESSION_PAYLOAD " << static_cast<std::uint32_t>(slot);
            if (recv(payload)) {
                return await_result::payload;
            }
            VLOG_LP(log_trace) << "socket is closed by the client abnormally";
            return await_result::socket_closed;
        case REQUEST_RESULT_SET_BYE_OK:
        {
            VLOG_LP(log_trace) << "--> REQUEST_RESULT_SET_BYE_OK " << static_cast<std::uint32_t>(slot);
            std::string dummy;
            if (recv(dummy)) {
                release_slot(slot);
                break;
            }
            VLOG_LP(log_trace) << "socket is closed by the client abnormally";
            return await_result::socket_closed;
        }
        case REQUEST_SESSION_HELLO:  // for backward compatibility
            if (recv(payload)) {
                std::string session_name = std::to_string(-1);  // dummy as this session will be closed soon.
                send_response(RESPONSE_SESSION_HELLO_OK, 0, session_name);
            } else {
                VLOG_LP(log_trace) << "socket is closed by the client abnormally";
            }
            continue;
        case REQUEST_SESSION_BYE:
            VLOG_LP(log_trace) << "--> REQUEST_SESSION_BYE ";
            if (recv(payload)) {
                std::unique_lock<std::mutex> lock(mutex_);
                session_closed_ = true;
                return await_result::termination_request;
            }
            VLOG_LP(log_trace) << "socket is closed by the client abnormally";
            return await_result::socket_closed;
        case REQUEST_ALIVE_CHECK:
            VLOG_LP(log_trace) << "--> REQUEST_ALIVE_CHECK ";
            break;
        default:
            LOG_LP(ERROR) << "illegal message type " << static_cast<std::uint32_t>(info);
            close();
            return await_result::illegal_message;  // to exit this thread
        }
    }
}

std::size_t stream_socket::strip(char c) {
    return (static_cast<std::uint32_t>(c) & 0xff);  // NOLINT
}

bool stream_socket::recv(std::string& payload) {
    char buffer[4];  // NOLINT
    if (!recv(&buffer[0], sizeof(int))) {
        return false;
    }
    unsigned int length = (strip(buffer[3]) << 24) | (strip(buffer[2]) << 16) | (strip(buffer[1]) << 8) | strip(buffer[0]);  // NOLINT

    if (length > 0) {
        payload.resize(length);
        char *data_buffer = payload.data();
        if (!recv(data_buffer, length)) {
            return false;
        }
    }
    return true;
}

bool stream_socket::recv(char* to, const std::size_t size) {  // NOLINT
    std::size_t received{};
    while (received < size) {
        auto s = ::recv(socket_, to + received, size - received, 0);  // NOLINT
        if (s > 0) {
            received += static_cast<std::size_t>(s);
            continue;
        }
        if (s < 0 && errno == EINTR) {
            continue;
        }
        return false;  // closed by the client (0), or an error such as ECONNRESET (-1)
    }
    return true;
}

void stream_socket::send_response(unsigned char info, std::uint16_t slot, std::string_view payload, bool force) {  // a support function, assumes caller hold lock
    char buffer[sizeof(std::uint16_t)];  // NOLINT
    std::unique_lock<std::mutex> lock(mutex_);
    if (session_closed_ && !force) {
        return;
    }
    send_all(&info, 1, MSG_NOSIGNAL);
    buffer[0] = slot & 0xff;  // NOLINT
    buffer[1] = (slot / 0x100) & 0xff;  // NOLINT
    send_all(&buffer[0], sizeof(std::uint16_t), MSG_MORE | MSG_NOSIGNAL);
    send_payload(payload);
}

void stream_socket::send_payload(std::string_view payload, bool msg_more) const {  // a support function, assumes caller hold lock
    unsigned int length = payload.length();
    char buffer[4];  // NOLINT
    buffer[0] = length & 0xff;  // NOLINT
    buffer[1] = (length / 0x100) & 0xff;  // NOLINT
    buffer[2] = (length / 0x10000) & 0xff;  // NOLINT
    buffer[3] = (length / 0x1000000) & 0xff;  // NOLINT
    if (length > 0) {
        send_all(&buffer[0], sizeof(length), MSG_MORE | MSG_NOSIGNAL);
        send_all(payload.data(), length, msg_more ? (MSG_MORE | MSG_NOSIGNAL) : MSG_NOSIGNAL);
    } else {
        send_all(&buffer[0], sizeof(length), msg_more ? (MSG_MORE | MSG_NOSIGNAL) : MSG_NOSIGNAL);
    }
}

bool stream_socket::send_all(const void* data, std::size_t length, int flags) const {
    const auto* p = static_cast<const char*>(data);
    while (length > 0) {
        auto sent = ::send(socket_, p, length, flags);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            VLOG_LP(log_debug) << "send() failed, errno = " << errno;
            return false;  // the disconnection is detected by await()
        }
        p += sent;  // NOLINT
        length -= static_cast<std::size_t>(sent);
    }
    return true;
}

void stream_socket::release_slot(unsigned int slot) {
    std::unique_lock<std::mutex> lock(slot_mutex_);
    if (sending_.at(slot) != sending_status::sending) {
        LOG_LP(ERROR) << "slot " << slot << " is already not sending";
        return;
    }
    sending_.at(slot) = sending_status::closed;
}

connection_socket::connection_socket(std::uint32_t port, std::size_t timeout, std::size_t socket_limit)
    : socket_limit_(socket_limit), timeout_(timeout) {
    // create a pipe
    if (pipe(&pair_[0]) != 0) {
        throw std::runtime_error("cannot create a pipe");
    }

    // create a socket
    socket_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socket_ < 0) {
        auto error_number = errno;
        ::close(pair_[0]);
        ::close(pair_[1]);
        throw std::runtime_error("cannot create a socket, errno = " + std::to_string(error_number));
    }
    const int enable = 1;
    if (setsockopt(socket_, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable)) < 0) {
        LOG_LP(ERROR) << "setsockopt() fail";
    }

    // Map the address and the port to the socket
    struct sockaddr_in socket_address{};
    socket_address.sin_family = AF_INET;
    socket_address.sin_port = htons(port);
    socket_address.sin_addr.s_addr = INADDR_ANY;
    if (bind(socket_, (struct sockaddr *) &socket_address, sizeof(socket_address)) != 0) {  // NOLINT
        // the destructor does not run when the constructor throws
        ::close(socket_);
        ::close(pair_[0]);
        ::close(pair_[1]);
        throw std::runtime_error("bind error, probably another server is running on the same port");
    }
    // listen the port
    listen(socket_, SOMAXCONN);
}

connection_socket::connection_socket(std::uint32_t port, std::size_t timeout)
    : connection_socket(port, timeout, default_socket_limit) {}

connection_socket::connection_socket(std::uint32_t port)
    : connection_socket(port, 1000, default_socket_limit) {}

std::unique_ptr<stream_socket> connection_socket::accept(const std::function<void(void)>& cleanup ) {
    cleanup();

    while (true) {
        struct timeval tv{};
        tv.tv_sec = static_cast<std::int64_t>(timeout_ / 1000);            // sec
        tv.tv_usec = static_cast<std::int64_t>((timeout_ % 1000) * 1000);  // usec
        FD_ZERO(&fds_);  // NOLINT
        if (is_socket_available()) {
            FD_SET(socket_, &fds_);  // NOLINT
        }
        FD_SET(pair_[0], &fds_);  // NOLINT
        if (auto rv = select(((pair_[0] > socket_) ? pair_[0] : socket_) + 1, &fds_, nullptr, nullptr, &tv); rv <= 0) {
            if (rv < 0) {
                if (errno != EINTR) {
                    throw std::runtime_error("select error, errno = " + std::to_string(errno));
                }
                continue;  // the fd_set is undefined on an error; retry
            }
            cleanup();
            continue;
        }
        if (FD_ISSET(socket_, &fds_)) {  // NOLINT
            // Accept a connection request
            struct sockaddr_in address{};
            unsigned int len = sizeof(address);
            int ts = ::accept(socket_, (struct sockaddr *)&address, &len);  // NOLINT
            if (ts == -1) {
                throw std::runtime_error("accept error");
            }
            std::stringstream ss{};
            ss << inet_ntoa(address.sin_addr) << ":" << ntohs(address.sin_port);
            return std::make_unique<stream_socket>(ts, ss.str(), this);
        }
        if (FD_ISSET(pair_[0], &fds_)) {  //  NOLINT
            char trash{};
            if (read(pair_[0], &trash, sizeof(trash)) <= 0) {
                throw std::runtime_error("pipe connection error");
            }
            return nullptr;
        }
        throw std::runtime_error("select error");
    }
}

void connection_socket::request_terminate() {
    if (write(pair_[1], "q", 1) <= 0) {
        LOG_LP(ERROR) << "fail to request terminate";
    }
}

connection_socket::~connection_socket() {
    close();
    ::close(pair_[0]);
    ::close(pair_[1]);
}

void connection_socket::close() const {
    if (!socket_closed_) {
        ::close(socket_);
        socket_closed_ = true;
    }
}

bool connection_socket::is_socket_available() {
    return num_open_.load() < socket_limit_;
}

bool connection_socket::wait_socket_available() {
    std::unique_lock<std::mutex> lock(num_mutex_);
    return num_condition_.wait_for(lock, std::chrono::seconds(5), [this](){ return is_socket_available(); });
}

void connection_socket::notify_of_close() {
    std::unique_lock<std::mutex> lock(num_mutex_);
    num_condition_.notify_one();
}

}  // namespace tateyama::endpoint::stream
