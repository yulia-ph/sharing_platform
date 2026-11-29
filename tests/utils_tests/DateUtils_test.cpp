#include <catch2/catch_test_macros.hpp>
#include <string>

#include "DateUtils.h"

using namespace share;

TEST_CASE("today and tomorrow return valid consecutive dates", "[date][utils]") {
    const std::string t = today();
    const std::string tmw = tomorrow();

    REQUIRE(isValidDate(t));
    REQUIRE(isValidDate(tmw));
    REQUIRE(inclusiveDays(t, tmw) == 2);
}

TEST_CASE("isValidDate validates format, ranges, and leap years", "[date][utils]") {
    SECTION("Valid dates") {
        REQUIRE(isValidDate("2026-05-01"));
        REQUIRE(isValidDate("1900-01-01"));
        REQUIRE(isValidDate("2100-12-31"));
        REQUIRE(isValidDate("2024-02-29"));
        REQUIRE(isValidDate("2000-02-29"));
    }

    SECTION("Invalid length and separators") {
        REQUIRE_FALSE(isValidDate(""));
        REQUIRE_FALSE(isValidDate("2026-5-1"));
        REQUIRE_FALSE(isValidDate("2026-05-011"));
        REQUIRE_FALSE(isValidDate("2026/05/01"));
        REQUIRE_FALSE(isValidDate("2026.05.01"));
        REQUIRE_FALSE(isValidDate("2026-05/01"));
    }

    SECTION("Non-digit characters in date components") {
        REQUIRE_FALSE(isValidDate("202a-05-01"));
        REQUIRE_FALSE(isValidDate("2026-0b-01"));
        REQUIRE_FALSE(isValidDate("2026-05-0c"));
    }

    SECTION("Out of range year, month, or day") {
        REQUIRE_FALSE(isValidDate("1899-12-31"));
        REQUIRE_FALSE(isValidDate("2101-01-01"));
        REQUIRE_FALSE(isValidDate("2026-00-15"));
        REQUIRE_FALSE(isValidDate("2026-13-15"));
        REQUIRE_FALSE(isValidDate("2026-05-00"));
        REQUIRE_FALSE(isValidDate("2026-04-31"));  
        REQUIRE_FALSE(isValidDate("2026-05-32"));  
    }

    SECTION("Non-leap years reject February 29") {
        REQUIRE_FALSE(isValidDate("2025-02-29"));
        REQUIRE_FALSE(isValidDate("1900-02-29"));
        REQUIRE_FALSE(isValidDate("2100-02-29"));
    }
}

TEST_CASE("inclusiveDays calculates inclusive day counts accurately", "[date][utils]") {
    SECTION("Invalid inputs or end earlier than start return 0") {
        REQUIRE(inclusiveDays("invalid", "2026-05-05") == 0);
        REQUIRE(inclusiveDays("2026-05-01", "invalid") == 0);
        REQUIRE(inclusiveDays("2026-05-10", "2026-05-05") == 0);
    }

    SECTION("Same day returns 1") {
        REQUIRE(inclusiveDays("2026-05-01", "2026-05-01") == 1);
    }

    SECTION("Multiple days within the same month") {
        REQUIRE(inclusiveDays("2026-05-01", "2026-05-05") == 5);
    }

    SECTION("Across month and year boundaries, including leap years") {
        REQUIRE(inclusiveDays("2025-02-01", "2025-03-01") == 29);
        REQUIRE(inclusiveDays("2024-02-01", "2024-03-01") == 30);
        REQUIRE(inclusiveDays("2025-12-31", "2026-01-02") == 3);
    }
}
