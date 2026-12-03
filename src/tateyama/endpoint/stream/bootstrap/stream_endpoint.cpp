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
#include "stream_endpoint.h"

namespace tateyama::framework {

}

namespace tateyama::framework {

stream_endpoint::~stream_endpoint() {
    VLOG(log_info) << "/:tateyama:lifecycle:component:<dtor> " << component_label;
}

bool stream_endpoint::setup(environment& env) {
    try {
        if (auto enabled_opt = env.configuration()->get_section("stream_endpoint")->get<bool>("enabled"); enabled_opt) {
            enabled_ = enabled_opt.value();
        }
        if (enabled_) {
            // create listener object
            listener_ = std::make_shared<tateyama::endpoint::stream::bootstrap::stream_listener>(env);
        }
        return true;
    } catch (std::runtime_error &err) {
        LOG_LP(ERROR) << "cannot launch tsurugidb as " << err.what();
        return false;
    } catch (std::exception &ex) {
        LOG_LP(ERROR) << "cannot launch tsurugidb as " << ex.what();
        return false;
    }
}

bool stream_endpoint::start(environment& env) {
    if (enabled_) {
        listener_thread_ = std::thread(std::ref(*listener_));
        listener_->arrive_and_wait();
        if (auto request_service = env.service_repository().find<tateyama::request::service::bridge>(); request_service) {
            request_service->register_endpoint_listener(listener_);
        }
        if (auto diagnostic_resource = env.resource_repository().find<tateyama::diagnostic::resource::diagnostic_resource>(); diagnostic_resource) {
            diagnostic_resource->add_print_callback("tateyama_stream_endpoint", [this](std::ostream& os) {
                listener_->print_diagnostic(os);
            });
        }
    }
    return true;
}

bool stream_endpoint::shutdown(environment& env) {
    if (enabled_) {
        // For clean up, shutdown can be called multiple times with/without setup()/start().
        if(listener_thread_.joinable()) {
            if(listener_) {
                listener_->terminate();
            }
            listener_thread_.join();
        }
        listener_.reset();
        if (auto diagnostic_resource = env.resource_repository().find<tateyama::diagnostic::resource::diagnostic_resource>(); diagnostic_resource) {
            diagnostic_resource->remove_print_callback("tateyama_stream_endpoint");
        }
    }
    return true;
}

std::string_view stream_endpoint::label() const noexcept {
    return component_label;
}

}  // namespace tateyama::framework
