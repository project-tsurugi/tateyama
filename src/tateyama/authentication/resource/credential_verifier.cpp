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
#include <tateyama/authentication/credential_verifier.h>

#include <stdexcept>
#include <utility>

#include <tateyama/api/configuration.h>

#include "bridge.h"
#include "tateyama/endpoint/common/administrators.h"

namespace tateyama::authentication {

class credential_verifier::impl {
public:
    explicit impl(framework::environment& env) :
        administrators_(env.configuration()),
        bridge_(find_bridge(env)) {
    }

    [[nodiscard]] bool enabled() const noexcept {
        return bridge_ != nullptr;
    }

    [[nodiscard]] std::optional<authenticated_user> verify(credential_kind kind, std::string_view credential) const {
        if (!bridge_) {
            return authenticated_user{};
        }
        std::optional<std::string> name{};
        switch (kind) {
            case credential_kind::encrypted: name = bridge_->verify_encrypted(std::string{credential}); break;
            case credential_kind::remember_me: name = bridge_->verify_token(credential); break;
            case credential_kind::none: break;
        }
        if (!name) {
            return std::nullopt;
        }
        auto type = administrators_.is_administrator(*name)
            ? api::server::user_type::administrator
            : api::server::user_type::standard;
        return authenticated_user{std::move(name), type};
    }

private:
    endpoint::common::administrators administrators_;
    std::shared_ptr<resource::bridge> bridge_;

    static std::shared_ptr<resource::bridge> find_bridge(framework::environment& env) {
        auto const& cfg = env.configuration();
        auto* section = cfg ? cfg->get_section("authentication") : nullptr;
        if (section == nullptr) {
            throw std::runtime_error("cannot find authentication section in the configuration");
        }
        auto enabled = section->get<bool>("enabled");
        if (!enabled) {
            throw std::runtime_error("cannot find authentication.enabled in the configuration");
        }
        if (!*enabled) {
            return nullptr;
        }
        auto bridge = env.resource_repository().find<resource::bridge>();
        if (!bridge) {
            throw std::runtime_error("authentication resource is not found");
        }
        return bridge;
    }
};

credential_verifier::credential_verifier(framework::environment& env) :
    impl_(std::make_unique<impl>(env)) {
}

credential_verifier::~credential_verifier() = default;
credential_verifier::credential_verifier(credential_verifier&&) noexcept = default;
credential_verifier& credential_verifier::operator=(credential_verifier&&) noexcept = default;

bool credential_verifier::enabled() const noexcept {
    return impl_->enabled();
}

std::optional<authenticated_user> credential_verifier::verify(credential_kind kind, std::string_view credential) const {
    return impl_->verify(kind, credential);
}

}  // namespace tateyama::authentication
