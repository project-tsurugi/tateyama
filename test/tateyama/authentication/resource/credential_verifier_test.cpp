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

#include <memory>
#include <string>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <tateyama/api/configuration.h>
#include <tateyama/authentication/resource/bridge.h>

#include "authentication_adapter_test.h"
#include "tateyama/authentication/resource/crypto/key.h"
#include "tateyama/endpoint/ipc/crypto/base64.h"
#include "tateyama/endpoint/ipc/crypto/rsa.h"

namespace tateyama::authentication {

class credential_verifier_test : public ::testing::Test {
protected:
    static framework::environment environment(bool enabled, std::string const& administrators) {
        auto cfg = api::configuration::create_configuration("",
            "[authentication]\n"
            "enabled=" + std::string{enabled ? "true" : "false"} + "\n"
            "url=http://localhost:8080/harinoki\n"
            "request_timeout=0\n"
            "administrators=" + administrators + "\n");
        framework::environment env{framework::boot_mode::database_server, cfg};
        auto bridge = std::make_shared<resource::bridge>();
        bridge->preset_authentication_adapter(std::make_unique<resource::authentication_adapter_test>(true));
        env.resource_repository().add(bridge);
        return env;
    }

    static std::string encrypt(std::string const& user, std::string const& password) {
        nlohmann::json json{};
        json["format_version"] = 1;
        json["user"] = user;
        json["password"] = password;
        namespace crypto = endpoint::ipc::crypto;
        crypto::rsa_encrypter rsa{crypto::base64_decode(std::string{resource::crypto::public_key})};
        std::string encrypted{};
        rsa.encrypt(json.dump(), encrypted);
        return crypto::base64_encode(encrypted);
    }
};

TEST_F(credential_verifier_test, accepts_everyone_as_administrator_if_disabled) {
    auto env = environment(false, "*");
    credential_verifier verifier{env};
    EXPECT_FALSE(verifier.enabled());
    for (auto kind : {credential_kind::none, credential_kind::encrypted, credential_kind::remember_me}) {
        auto user = verifier.verify(kind, "ignored");
        ASSERT_TRUE(user);
        EXPECT_FALSE(user->name);
        EXPECT_EQ(user->type, api::server::user_type::administrator);
    }
}

TEST_F(credential_verifier_test, verifies_encrypted_credential) {
    auto env = environment(true, "admin");
    credential_verifier verifier{env};
    EXPECT_TRUE(verifier.enabled());

    auto user = verifier.verify(credential_kind::encrypted, encrypt("user", "pass"));
    ASSERT_TRUE(user);
    EXPECT_EQ(user->name, "user");
    EXPECT_EQ(user->type, api::server::user_type::standard);

    auto admin = verifier.verify(credential_kind::encrypted, encrypt("admin", "test"));
    ASSERT_TRUE(admin);
    EXPECT_EQ(admin->name, "admin");
    EXPECT_EQ(admin->type, api::server::user_type::administrator);
}

TEST_F(credential_verifier_test, rejects_missing_or_invalid_credential) {
    auto env = environment(true, "admin");
    credential_verifier verifier{env};
    EXPECT_FALSE(verifier.verify(credential_kind::none, ""));
    EXPECT_FALSE(verifier.verify(credential_kind::encrypted, encrypt("user", "wrong")));
    EXPECT_THROW((void) verifier.verify(credential_kind::remember_me, "invalid"), std::runtime_error);
}

TEST_F(credential_verifier_test, requires_authentication_resource_if_enabled) {
    auto cfg = api::configuration::create_configuration("",
        "[authentication]\nenabled=true\nadministrators=*\n");
    framework::environment env{framework::boot_mode::database_server, cfg};
    EXPECT_THROW(credential_verifier{env}, std::runtime_error);
}

}  // namespace tateyama::authentication
