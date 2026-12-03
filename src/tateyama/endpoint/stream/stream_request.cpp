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

#include "stream_request.h"

namespace tateyama::endpoint::stream {

std::string_view
stream_request::payload() const {
    VLOG_LP(log_trace) << static_cast<const void*>(&session_socket_) << " length = " << payload_.length();  //NOLINT
    return payload_;
}

}

namespace tateyama::endpoint::stream {

stream_request::stream_request(stream_socket& session_socket,
                        std::string& payload,
                        tateyama::endpoint::common::resources& resources,
                        std::size_t local_id,
                        const tateyama::endpoint::common::configuration& conf)
    : tateyama::endpoint::common::request(resources, local_id, conf), session_socket_(session_socket) {
    endpoint::common::parse_result res{};
    parse_framework_header(payload, res);
    payload_ = res.payload_;
}

}  // namespace tateyama::endpoint::stream
