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
#include <array>
#include <exception>

#include <tateyama/endpoint/common/request.h>

#include "server_wires.h"
#include "tateyama/logging_helper.h"

namespace tateyama::endpoint::ipc {

/**
 * @brief request object for ipc_endpoint
 */
class alignas(64) ipc_request : public tateyama::endpoint::common::request {
    constexpr static std::size_t SPO_SIZE = 256;

public:
    /**
     * @brief Create a request object by reading the request message from the request wire.
     * @details Reads the message of the length given by the header, parses its framework header,
     * keeps the payload, and disposes of the message in the request wire.
     * @param server_wire the server wire container of the session
     * @param header the message header of the request
     * @param recources the resources of the session
     * @param local_id the session-local id of this request
     * @param conf the endpoint configuration
     */
    ipc_request(server_wire_container& server_wire,
                tateyama::common::wire::message_header& header,
                tateyama::endpoint::common::resources& recources,
                std::size_t local_id,
                const tateyama::endpoint::common::configuration& conf);

    ipc_request() = delete;

    [[nodiscard]] std::string_view payload() const override {
        VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " length = " << payload_.length() << " slot = " << index_;  //NOLINT
        return payload_;
    }

    /**
     * @brief Dispose of the request.
     * @details This implementation only outputs a trace log; the message in the request wire
     * has already been disposed of by the constructor.
     */
    void dispose() {
        VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " slot = " << index_;  //NOLINT
    }

private:
    server_wire_container& server_wire_;
    const std::size_t length_;
    const std::size_t index_;

    std::string payload_{};
    std::array<char, SPO_SIZE> spo_{};
    std::string long_payload_{};
};

}
