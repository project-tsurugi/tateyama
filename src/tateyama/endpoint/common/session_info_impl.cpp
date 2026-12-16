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

#include "session_info_impl.h"

namespace tateyama::endpoint::common {

tateyama::api::server::user_type session_info_impl::user_type() const noexcept {
    if (user_name_opt_) {
        return administrators_.is_administrator(user_name_opt_.value()) ? tateyama::api::server::user_type::administrator : tateyama::api::server::user_type::standard;
    }
    return tateyama::api::server::user_type::administrator;
}

}  // namespace tateyama::endpoint::common
