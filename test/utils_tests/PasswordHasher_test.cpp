#include "PasswordHasher.h"

#include <catch2/catch_test_macros.hpp>
#include <string>

using share::hashPassword;
using share::verifyPassword;

TEST_CASE("hashPassword generates valid Argon2id hashes with unique salts", "[password][hasher]") {
    SECTION("Produces non-empty Argon2id hash string") {
        const std::string hash = hashPassword("StrongPassword123!");
        REQUIRE_FALSE(hash.empty());
        REQUIRE(hash.rfind("$argon2id$", 0) == 0);
    }

    SECTION("Generates different hashes for the same password due to random salt") {
        const std::string password = "SamePassword456";
        const std::string hash1 = hashPassword(password);
        const std::string hash2 = hashPassword(password);

        REQUIRE(hash1 != hash2);
        REQUIRE(verifyPassword(password, hash1));
        REQUIRE(verifyPassword(password, hash2));
    }

    SECTION("Handles empty password string") {
        const std::string hash = hashPassword("");
        REQUIRE_FALSE(hash.empty());
        REQUIRE(verifyPassword("", hash));
        REQUIRE_FALSE(verifyPassword("non-empty", hash));
    }
}

TEST_CASE("verifyPassword validates passwords and handles invalid hashes safely",
          "[password][hasher]") {
    const std::string password = "MySecretPassword!@#";
    const std::string validHash = hashPassword(password);

    SECTION("Returns true for matching password") {
        REQUIRE(verifyPassword(password, validHash));
    }

    SECTION("Returns false for wrong password or case mismatch") {
        REQUIRE_FALSE(verifyPassword("WrongPassword", validHash));
        REQUIRE_FALSE(verifyPassword("mysecretpassword!@#", validHash));
        REQUIRE_FALSE(verifyPassword("", validHash));
    }

    SECTION("Returns false for malformed or empty stored hash") {
        REQUIRE_FALSE(verifyPassword(password, ""));
        REQUIRE_FALSE(verifyPassword(password, "not-a-valid-argon2-hash"));
        REQUIRE_FALSE(verifyPassword(password, "$argon2id$v=19$m=65536,t=2,p=1$corrupted"));
    }
}
