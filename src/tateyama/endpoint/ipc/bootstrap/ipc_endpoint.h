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

#include <memory>

#include <tateyama/api/configuration.h>
#include <tateyama/framework/environment.h>
#include <tateyama/framework/endpoint.h>
#include <tateyama/status/resource/bridge.h>
#include <tateyama/request/service/bridge.h>
#include <tateyama/diagnostic/resource/diagnostic_resource.h>

#include "ipc_listener.h"

namespace tateyama::framework {

/**
 * @brief ipc endpoint component
 */
class ipc_endpoint : public endpoint {
public:

    //@brief human readable label of this component
    static constexpr std::string_view component_label = "ipc_endpoint";

    /**
     * @brief construct the object
     */
    ipc_endpoint() = default;

    ~ipc_endpoint() override {
        VLOG(log_info) << "/:tateyama:lifecycle:component:<dtor> " << component_label;
    }

    ipc_endpoint(ipc_endpoint const& other) = delete;
    ipc_endpoint& operator=(ipc_endpoint const& other) = delete;
    ipc_endpoint(ipc_endpoint&& other) noexcept = delete;
    ipc_endpoint& operator=(ipc_endpoint&& other) noexcept = delete;

    bool setup(environment& env) override;

    bool start(environment& env) override;

    bool shutdown(environment& env) override;

    [[nodiscard]] std::string_view label() const noexcept override {
        return component_label;
    }

private:
    std::shared_ptr<tateyama::endpoint::ipc::bootstrap::ipc_listener> listener_;
    std::thread listener_thread_;
};

}

