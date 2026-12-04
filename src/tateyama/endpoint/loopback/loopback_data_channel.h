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
#pragma once

#include <mutex>
#include <vector>

#include <tateyama/api/server/data_channel.h>

#include "loopback_data_writer.h"

namespace tateyama::endpoint::loopback {

class loopback_data_channel: public tateyama::api::server::data_channel {
public:
    /**
     * @brief create loopback_data_channel
     * @param name the name of this data channel
     */
    explicit loopback_data_channel(std::string_view name);
    /**
     * @brief accessor to the name of this data channel
     * @return the channel name given at construction
     */
    [[nodiscard]] std::string const& name() const noexcept;

    /**
     * @brief create a new loopback_data_writer and register it to this channel
     * @param writer the output parameter to receive the acquired writer
     * @return tateyama::status::ok always
     */
    tateyama::status acquire(std::shared_ptr<tateyama::api::server::writer> &writer) override;
    /**
     * @brief release the writer and move its committed data into this channel
     * @details the writer is removed from this channel, and its committed data are appended to the committed data list of this channel.
     * @param writer the writer acquired from this channel
     * @return tateyama::status::ok if the writer was released
     * @return tateyama::status::not_found if the writer was not acquired from this channel
     */
    tateyama::status release(tateyama::api::server::writer &writer) override;

    // just for unit test
    /**
     * @brief accessor to the committed data moved from the released writers
     * @return the list of committed data
     */
    [[nodiscard]] std::vector<std::string> const& committed_data() const noexcept;

    /**
     * @brief take out the committed data moved from the released writers
     * @details the committed data list of this channel becomes empty after this call.
     * @return the list of committed data
     */
    [[nodiscard]] std::vector<std::string> release_committed_data() noexcept;
private:
    const std::string name_;

    std::mutex mtx_writers_ { };
    std::vector<std::shared_ptr<loopback_data_writer>> writers_ { };

    std::mutex mtx_committed_data_list_ { };
    std::vector<std::string> committed_data_list_ { };
};

} // namespace tateyama::endpoint::loopback
