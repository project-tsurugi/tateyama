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

#include <string_view>

#include <tateyama/endpoint/common/request.h>

#include "stream.h"

namespace tateyama::endpoint::stream {

/**
 * @brief request object for stream_endpoint
 */
class alignas(64) stream_request : public tateyama::endpoint::common::request {
public:
    stream_request() = delete;
    /**
     * @brief Construct a new object from a received request message.
     * @details Parses the framework header of the message and keeps the remaining payload.
     * @param session_socket the stream_socket that received the request
     * @param payload the received message including the framework header
     * @param resources the resources of the session
     * @param local_id the request id local to the session
     * @param conf the endpoint configuration
     */
    explicit stream_request(stream_socket& session_socket,
                            std::string& payload,
                            tateyama::endpoint::common::resources& resources,
                            std::size_t local_id,
                            const tateyama::endpoint::common::configuration& conf);

    [[nodiscard]] std::string_view payload() const override {
        VLOG_LP(log_trace) << static_cast<const void*>(&session_socket_) << " length = " << payload_.length();  //NOLINT
        return payload_;
    }

private:
    stream_socket& session_socket_;

    std::string payload_{};
};

}
