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
    ipc_request(server_wire_container& server_wire,
                tateyama::common::wire::message_header& header,
                tateyama::endpoint::common::resources& recources,
                std::size_t local_id,
                const tateyama::endpoint::common::configuration& conf);

    ipc_request() = delete;

    [[nodiscard]] std::string_view payload() const override;
    void dispose();

private:
    server_wire_container& server_wire_;
    const std::size_t length_;
    const std::size_t index_;

    std::string payload_{};
    std::array<char, SPO_SIZE> spo_{};
    std::string long_payload_{};
};

}
