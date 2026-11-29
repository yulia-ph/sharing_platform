#include "AuthService.h"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "Database.h"
#include "UserRepository.h"

using namespace share;

namespace {

void initUsersSchema(Database& db) {
    db.exec(R"(
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT NOT NULL UNIQUE,
            password_hash TEXT NOT NULL
        );
    )");
}

}  // namespace

TEST_CASE("AuthService::registerUser validates input and registers users", "[auth][service]") {
    Database db(":memory:");
    initUsersSchema(db);
    UserRepository userRepo(db);
    AuthService auth(userRepo);

    SECTION("Rejects username shorter than 3 or longer than 20 characters") {
        auto resShort = auth.registerUser("ab", "password123", "password123");
        REQUIRE_FALSE(resShort.ok);
        REQUIRE(resShort.message == "Username must be from 3 to 20 characters");

        auto resLong = auth.registerUser("abcdefghijklmnopqrstu", "password123", "password123");
        REQUIRE_FALSE(resLong.ok);
        REQUIRE(resLong.message == "Username must be from 3 to 20 characters");
        REQUIRE(auth.GetUsersCount() == 0);
    }

    SECTION("Rejects username with invalid characters") {
        auto resSpace = auth.registerUser("user name", "password123", "password123");
        REQUIRE_FALSE(resSpace.ok);
        REQUIRE(resSpace.message == "Username must be all letters, numbers and _");

        auto resDash = auth.registerUser("user-name", "password123", "password123");
        REQUIRE_FALSE(resDash.ok);
        REQUIRE(resDash.message == "Username must be all letters, numbers and _");
    }

    SECTION("Rejects mismatched passwords") {
        auto res = auth.registerUser("valid_user_1", "password123", "password124");
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Typo in the second password");
    }

    SECTION("Rejects password shorter than 6 characters") {
        auto res = auth.registerUser("valid_user_1", "12345", "12345");
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Password must be at least 6 characters");
    }

    SECTION("Registers valid user successfully and prevents duplicate usernames") {
        auto res1 = auth.registerUser("Alice_2026", "secret123", "secret123");
        REQUIRE(res1.ok);
        REQUIRE(auth.GetUsersCount() == 1);

        auto resDup = auth.registerUser("Alice_2026", "anotherPass", "anotherPass");
        REQUIRE_FALSE(resDup.ok);
        REQUIRE(resDup.message == "This username is already taken");
        REQUIRE(auth.GetUsersCount() == 1);
    }
}

TEST_CASE("AuthService::login authenticates users and rejects invalid credentials",
          "[auth][service]") {
    Database db(":memory:");
    initUsersSchema(db);
    UserRepository userRepo(db);
    AuthService auth(userRepo);

    REQUIRE(auth.registerUser("bob_builder", "SecurePass!", "SecurePass!").ok);

    SECTION("Returns user id for valid username and password") {
        auto userId = auth.login("bob_builder", "SecurePass!");
        REQUIRE(userId.has_value());
        REQUIRE(*userId == 1);

        auto found = userRepo.findById(*userId);
        REQUIRE(found.has_value());
        REQUIRE(found->username == "bob_builder");
        REQUIRE_FALSE(userRepo.findById(999).has_value());
    }

    SECTION("Returns nullopt for non-existent user") {
        auto userId = auth.login("unknown_user", "SecurePass!");
        REQUIRE_FALSE(userId.has_value());
    }

    SECTION("Returns nullopt for incorrect password") {
        auto userId = auth.login("bob_builder", "WrongPassword");
        REQUIRE_FALSE(userId.has_value());
    }
}

TEST_CASE("AuthService session management (create, lookup, logout)", "[auth][service]") {
    Database db(":memory:");
    initUsersSchema(db);
    UserRepository userRepo(db);
    AuthService auth(userRepo);

    SECTION("Creates unique 32-char hex session IDs and resolves userId") {
        const std::string s1 = auth.createSession(42);
        const std::string s2 = auth.createSession(42);

        REQUIRE(s1.size() == 32);
        REQUIRE(s2.size() == 32);
        REQUIRE(s1 != s2);

        auto resolved1 = auth.userIdBySession(s1);
        REQUIRE(resolved1.has_value());
        REQUIRE(*resolved1 == 42);
    }

    SECTION("Returns nullopt for empty or unknown session ID") {
        REQUIRE_FALSE(auth.userIdBySession("").has_value());
        REQUIRE_FALSE(auth.userIdBySession("nonexistent_session_id_1234567890").has_value());
    }

    SECTION("logoutUser removes active session") {
        const std::string sessionId = auth.createSession(7);
        REQUIRE(auth.userIdBySession(sessionId).has_value());

        auth.logoutUser(sessionId);
        REQUIRE_FALSE(auth.userIdBySession(sessionId).has_value());

        REQUIRE_NOTHROW(auth.logoutUser(sessionId));
    }
}
