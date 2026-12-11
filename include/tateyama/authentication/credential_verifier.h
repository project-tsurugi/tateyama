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
#include <optional>
#include <string>
#include <string_view>

#include <tateyama/api/server/session_info.h>
#include <tateyama/framework/environment.h>

namespace tateyama::authentication {

/**
 * @brief the kind of a client credential
 * @details the same as the credential in the endpoint handshake (tateyama.proto.endpoint.request.Credential)
 */
enum class credential_kind {
    /// @brief no credential
    none,

    /// @brief the encrypted and base64 encoded user name and password
    encrypted,

    /// @brief the token issued by the authentication manager
    remember_me,
};

/**
 * @brief a verified client
 */
struct authenticated_user {
    /// @brief the user name, or empty if authentication is disabled
    std::optional<std::string> name{};

    /// @brief the user type
    api::server::user_type type{api::server::user_type::administrator};
};

/**
 * @brief verifies client credentials in the same way as the endpoint handshake
 * @details This is for services that accept clients without the endpoints, such as gRPC services.
 *     If authentication is disabled, every client is accepted as an administrator without a user name.
 *     Otherwise a valid credential is required, and the user type follows authentication.administrators.
 */
class credential_verifier {
public:
    /**
     * @brief creates a new object from the environment
     * @param env the environment that has the configuration and the authentication resource
     * @throws std::runtime_error if the authentication configuration is invalid,
     *     or if authentication is enabled and the authentication resource is not found
     */
    explicit credential_verifier(framework::environment& env);

    ~credential_verifier();

    credential_verifier(credential_verifier const&) = delete;
    credential_verifier& operator=(credential_verifier const&) = delete;
    credential_verifier(credential_verifier&&) noexcept;
    credential_verifier& operator=(credential_verifier&&) noexcept;

    /**
     * @brief returns whether authentication is enabled
     * @return true if authentication is enabled
     */
    [[nodiscard]] bool enabled() const noexcept;

    /**
     * @brief verifies a credential
     * @param kind the kind of the credential
     * @param credential the credential, ignored if kind is credential_kind::none
     * @return the verified client
     * @return std::nullopt if authentication is enabled and the credential is missing or invalid
     * @throws std::runtime_error if the authentication service is not available, or failed to verify the credential
     */
    [[nodiscard]] std::optional<authenticated_user> verify(credential_kind kind, std::string_view credential) const;

private:
    class impl;
    std::unique_ptr<impl> impl_;
};

}  // namespace tateyama::authentication
