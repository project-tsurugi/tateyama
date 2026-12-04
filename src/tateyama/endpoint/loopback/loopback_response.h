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

#include <map>
#include <mutex>

#include <tateyama/api/server/response.h>

#include "loopback_data_writer.h"
#include "loopback_data_channel.h"

namespace tateyama::endpoint::loopback {

class loopback_response: public tateyama::api::server::response {
public:
    /**
     * @see tateyama::server::response::session_id()
     */
    void session_id(std::size_t id) override;

    /**
     * @brief accessor to the session identifier set to this response
     * @return the session identifier
     */
    [[nodiscard]] std::size_t session_id() const noexcept;

    /**
     * @see tateyama::server::response::body_head()
     */
    tateyama::status body_head(std::string_view body_head) override;

    /**
     * @brief accessor to the body head set to this response
     * @return the view to the body head
     */
    [[nodiscard]] std::string_view body_head() const noexcept;

    /**
     * @see tateyama::server::response::body()
     */
    tateyama::status body(std::string_view body) override;

    /**
     * @brief accessor to the body set to this response
     * @return the view to the body
     */
    [[nodiscard]] std::string_view body() const noexcept;

    /**
     * @see tateyama::server::response::error()
     */
    void error(proto::diagnostics::Record const& record) override;

    /**
     * @brief accessor to the error record set to this response
     * @return the error record
     */
    [[nodiscard]] proto::diagnostics::Record const& error() const noexcept;

    /**
     * @see tateyama::server::response::acquire_channel()
     */
    tateyama::status acquire_channel(std::string_view name, std::shared_ptr<tateyama::api::server::data_channel> &ch, std::size_t max_writer_count)
            override;

    /**
     * @see tateyama::server::response::release_channel()
     */
    tateyama::status release_channel(tateyama::api::server::data_channel &ch) override;

    /**
     * @see tateyama::server::response::check_cancel()
     */
    [[nodiscard]] bool check_cancel() const override;

    /**
     * @see tateyama::server::response::add_blob()
     */
    tateyama::status add_blob([[maybe_unused]] std::unique_ptr<tateyama::api::server::blob_info> blob) override;

    // just for unit test
    /**
     * @brief accessor to the committed data of all released channels
     * @return the map from channel name to the list of committed data
     */
    [[nodiscard]] std::map<std::string, std::vector<std::string>, std::less<>> const& all_committed_data() const noexcept;

    /**
     * @brief take out the committed data of all channels released by release_channel()
     * @return the map from channel name to the list of committed data; the data are removed from this object
     * @pre the writers have been committed and released, and the channels have been released by the service,
     * as the data of channels or writers not released yet are not included
     * @note this method is intended to call only once after all writing operations are finished clean
     */
    [[nodiscard]] std::map<std::string, std::vector<std::string>, std::less<>> release_all_committed_data() noexcept;

private:
    std::size_t session_id_ { };
    std::string body_head_ { };
    std::string body_ { };
    proto::diagnostics::Record error_rec_ { };

    std::mutex mtx_channel_map_ { };
    /*
     * @brief acquired channel map
     * @details add data_channel when acquired, remove it when it's released
     * @note it's empty if all data channels are released
     * @attention use mtx_channel_map_ to be thread-safe
     */
    std::map<std::string, std::shared_ptr<tateyama::api::server::data_channel>, std::less<>> channel_map_ { };

    std::mutex mtx_committed_data_map_ { };
    /*
     * @brief all committed data of all data channels
     * Data queue is filled only when the channel is released
     * @attention use mtx_committed_data_map_ to be thread-safe
     * @see notes of all_committed_data()
     */
    std::map<std::string, std::vector<std::string>, std::less<>> committed_data_map_ { };
};

} // namespace tateyama::endpoint::loopback
