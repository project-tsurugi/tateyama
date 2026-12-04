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
#include <glog/logging.h>

#include <tateyama/logging.h>

#include "ipc_request.h"

namespace tateyama::endpoint::ipc {

std::string_view
ipc_request::payload() const {
    VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " length = " << payload_.length() << " slot = " << index_;  //NOLINT
    return payload_;
}

void
ipc_request::dispose() {
    VLOG_LP(log_trace) << static_cast<const void*>(&server_wire_) << " slot = " << index_;  //NOLINT
}

}

namespace tateyama::endpoint::ipc {

ipc_request::ipc_request(server_wire_container& server_wire,
            tateyama::common::wire::message_header& header,
            tateyama::endpoint::common::resources& recources,
            std::size_t local_id,
            const tateyama::endpoint::common::configuration& conf)
    : tateyama::endpoint::common::request(recources, local_id, conf),
      server_wire_(server_wire),
      length_(header.get_length()),
      index_(header.get_idx()) {

    std::string_view message{};
    auto *request_wire = server_wire_.get_request_wire();

    if (length_ <= SPO_SIZE) {
        request_wire->read(spo_.data());
        message = std::string_view(spo_.data(), length_);
    } else {
        long_payload_.resize(length_);
        request_wire->read(long_payload_.data());
        message = std::string_view(long_payload_.data(), length_);
    }
    endpoint::common::parse_result res{};
    parse_framework_header(message, res);
    payload_ = res.payload_;
    request_wire->dispose();
}

}  // namespace tateyama::endpoint::ipc
