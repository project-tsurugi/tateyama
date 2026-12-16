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

#include <memory>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/endpoint.h>
#include <tateyama/request/service/bridge.h>
#include <tateyama/diagnostic/resource/diagnostic_resource.h>

#include "stream_listener.h"

namespace tateyama::framework {

/**
 * @brief stream endpoint component
 */
class stream_endpoint : public endpoint {
public:

    //@brief human readable label of this component
    static constexpr std::string_view component_label = "stream_endpoint";

    /**
     * @brief construct the object
     */
    stream_endpoint() = default;

    ~stream_endpoint() override {
        VLOG(log_info) << "/:tateyama:lifecycle:component:<dtor> " << component_label;
    }

    stream_endpoint(stream_endpoint const& other) = delete;
    stream_endpoint& operator=(stream_endpoint const& other) = delete;
    stream_endpoint(stream_endpoint&& other) noexcept = delete;
    stream_endpoint& operator=(stream_endpoint&& other) noexcept = delete;

    bool setup(environment& env) override;

    bool start(environment& env) override;

    bool shutdown(environment& env) override;

    [[nodiscard]] std::string_view label() const noexcept override {
        return component_label;
    }

private:
    std::shared_ptr<tateyama::endpoint::stream::bootstrap::stream_listener> listener_;
    std::thread listener_thread_;
    bool enabled_{true};
};

}
