#include "BookingCharge.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <limits>

using Catch::Matchers::WithinAbs;
using share::bookingCharge;
using share::BookingStatus;

TEST_CASE("bookingCharge: invalid inputs and early returns", "[booking][charge]") {
    SECTION("Zero or negative pricePerDay returns 0") {
        REQUIRE(bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-03",
                              0.0) == 0.0);
        REQUIRE(bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-03",
                              -15.5) == 0.0);
    }

    SECTION("NaN and infinity values in pricePerDay return 0") {
        const double nanVal = std::numeric_limits<double>::quiet_NaN();
        const double infVal = std::numeric_limits<double>::infinity();

        REQUIRE(bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-03",
                              nanVal) == 0.0);
        REQUIRE(bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-03",
                              infVal) == 0.0);
    }

    SECTION("Today earlier than startDate returns 0") {
        REQUIRE(bookingCharge(BookingStatus::Reserved, "2026-05-10", "2026-05-15", "2026-05-09",
                              100.0) == 0.0);
        REQUIRE(bookingCharge(BookingStatus::Active, "2026-05-10", "2026-05-15", "2026-05-09",
                              100.0) == 0.0);
    }

    SECTION("Inactive statuses (Returned, Cancelled) return 0") {
        REQUIRE(bookingCharge(BookingStatus::Returned, "2026-05-01", "2026-05-05", "2026-05-03",
                              100.0) == 0.0);
        REQUIRE(bookingCharge(BookingStatus::Cancelled, "2026-05-01", "2026-05-05", "2026-05-03",
                              100.0) == 0.0);
    }
}

TEST_CASE("bookingCharge: Reserved status (0.25 rate)", "[booking][charge]") {
    SECTION("Charges 0.25 rate from startDate through today when today <= endDate") {
        double charge =
            bookingCharge(BookingStatus::Reserved, "2026-05-01", "2026-05-05", "2026-05-03", 100.0);
        REQUIRE_THAT(charge, WithinAbs(75.0, 1e-9));
    }

    SECTION("Caps charge at endDate when today > endDate") {
        double charge =
            bookingCharge(BookingStatus::Reserved, "2026-05-01", "2026-05-05", "2026-05-10", 100.0);
        REQUIRE_THAT(charge, WithinAbs(125.0, 1e-9));
    }
}

TEST_CASE("bookingCharge: Active and Overdue statuses", "[booking][charge]") {
    SECTION("Charges 1.0 rate through today when today < endDate") {
        double charge =
            bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-03", 100.0);
        REQUIRE_THAT(charge, WithinAbs(300.0, 1e-9));
    }

    SECTION("Charges 1.0 rate on the final day (today == endDate) with no overdue penalty") {
        double charge =
            bookingCharge(BookingStatus::Active, "2026-05-01", "2026-05-05", "2026-05-05", 100.0);
        REQUIRE_THAT(charge, WithinAbs(500.0, 1e-9));
    }

    SECTION("Charges 1.0 rate for regular days and 2.0 rate for days after endDate") {
        double charge =
            bookingCharge(BookingStatus::Overdue, "2026-05-01", "2026-05-05", "2026-05-07", 100.0);
        REQUIRE_THAT(charge, WithinAbs(900.0, 1e-9));
    }

    SECTION("Rounds result properly to kopecks (2 decimal places)") {
        double chargeDown = bookingCharge(BookingStatus::Reserved, "2026-05-01", "2026-05-05",
                                          "2026-05-01", 10.126);
        REQUIRE_THAT(chargeDown, WithinAbs(2.53, 1e-9));

        double chargeUp =
            bookingCharge(BookingStatus::Reserved, "2026-05-01", "2026-05-05", "2026-05-01", 10.14);
        REQUIRE_THAT(chargeUp, WithinAbs(2.54, 1e-9));
    }
}
