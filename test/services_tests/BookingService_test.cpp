#include "BookingService.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "BookingRepository.h"
#include "Database.h"
#include "DateUtils.h"
#include "Entities.h"
#include "Enums.h"
#include "ItemRepository.h"
#include "Result.h"

using namespace share;
using Catch::Approx;

namespace {

std::string shiftDays(const std::string& date, int days) {
    int y = 0, m = 0, d = 0;
    std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d);
    std::tm t{};
    t.tm_year = y - 1900;
    t.tm_mon = m - 1;
    t.tm_mday = d;
    t.tm_hour = 12;
    std::time_t tt = std::mktime(&t);
    tt += static_cast<std::time_t>(days) * 86400;
    std::tm* nt = std::gmtime(&tt);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", nt);
    return buf;
}

void initSchema(Database& db) {
    db.exec(R"(
        CREATE TABLE users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT NOT NULL UNIQUE,
            password_hash TEXT NOT NULL
        );
        CREATE TABLE items (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            owner_id INTEGER NOT NULL REFERENCES users(id),
            title TEXT NOT NULL,
            description TEXT,
            category TEXT NOT NULL DEFAULT 'other',
            city TEXT NOT NULL DEFAULT '',
            price_per_day REAL NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL DEFAULT (date('now')),
            is_deleted INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE bookings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            item_id INTEGER NOT NULL REFERENCES items(id),
            borrower_id INTEGER NOT NULL REFERENCES users(id),
            start_date TEXT NOT NULL,
            end_date TEXT NOT NULL,
            status TEXT NOT NULL DEFAULT 'reserved',
            returned_at TEXT,
            amount REAL,
            paid INTEGER NOT NULL DEFAULT 0,
            notice TEXT,
            owner_notice TEXT,
            created_at TEXT NOT NULL DEFAULT (date('now')),
            CHECK (start_date <= end_date)
        );
        CREATE INDEX idx_items_owner ON items(owner_id);
        CREATE INDEX idx_items_category ON items(category);
        CREATE INDEX idx_bookings_item_dates ON bookings(item_id, start_date, end_date);
        CREATE INDEX idx_bookings_borrower ON bookings(borrower_id);
    )");
}

void seedUser(Database& db, int id, const std::string& username) {
    db.exec("INSERT INTO users (id, username, password_hash) VALUES (" + std::to_string(id) +
            ", '" + username + "', 'hash');");
}

void seedItem(Database& db, int id, int ownerId, const std::string& title, double pricePerDay,
              int deleted = 0) {
    db.exec("INSERT INTO items (id, owner_id, title, price_per_day, is_deleted) VALUES (" +
            std::to_string(id) + ", " + std::to_string(ownerId) + ", '" + title + "', " +
            std::to_string(pricePerDay) + ", " + std::to_string(deleted) + ");");
}

Booking makeBooking(int itemId, int borrowerId, int ownerId, const std::string& start,
                    const std::string& end, BookingStatus status, double pricePerDay = 100.0) {
    Booking b{};
    b.itemId = itemId;
    b.borrowerId = borrowerId;
    b.ownerId = ownerId;
    b.startDate = start;
    b.endDate = end;
    b.status = status;
    b.createdAt = share::today();
    b.pricePerDay = pricePerDay;
    b.paid = false;
    return b;
}

struct Env {
    Database db;
    BookingRepository bookings;
    ItemRepository items;
    BookingService service;
    std::string today;

    Env()
        : db(":memory:"), bookings(db), items(db), service(bookings, items), today(share::today()) {
        initSchema(db);
        seedUser(db, 1, "alice");
        seedUser(db, 2, "bob");
        seedItem(db, 1, 2, "Drill", 100.0);
    }
};

int seedBooking(Env& env, const Booking& b) {
    int id = env.bookings.insertBooking(b);
    if (b.status != BookingStatus::Reserved) {
        env.bookings.updateBookingStatus(id, bookingStatusToString(b.status));
    }
    return id;
}

}  // namespace

TEST_CASE("BookingService::createBooking validates input", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;
    const std::string start = shiftDays(t0, 1);
    const std::string end = shiftDays(t0, 3);

    SECTION("Rejects non-positive item id") {
        auto res = env.service.createBooking(0, 1, start, end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid item id");
    }

    SECTION("Rejects non-positive borrower id") {
        auto res = env.service.createBooking(1, 0, start, end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Not logged in");
    }

    SECTION("Rejects malformed dates") {
        auto res = env.service.createBooking(1, 1, "not-a-date", end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid date");
    }

    SECTION("Rejects end before start (zero inclusive days)") {
        auto res = env.service.createBooking(1, 1, end, start);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid date");
    }

    SECTION("Rejects start date in the past") {
        auto res = env.service.createBooking(1, 1, shiftDays(t0, -3), shiftDays(t0, -1));
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid date");
    }

    SECTION("Rejects unknown item") {
        auto res = env.service.createBooking(999, 1, start, end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects soft-deleted item") {
        seedItem(env.db, 2, 2, "Hammer", 50.0, 1);
        auto res = env.service.createBooking(2, 1, start, end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects booking own item") {
        auto res = env.service.createBooking(1, 2, start, end);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You cannot book your own item");
    }

    SECTION("Rejects overlapping busy dates") {
        Booking existing = makeBooking(1, 1, 2, start, end, BookingStatus::Reserved);
        REQUIRE(seedBooking(env, existing) > 0);

        auto res = env.service.createBooking(1, 1, shiftDays(t0, 2), shiftDays(t0, 4));
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "These dates are busy");
    }

    SECTION("Accepts adjacent (non-overlapping) dates") {
        Booking existing = makeBooking(1, 1, 2, start, end, BookingStatus::Reserved);
        REQUIRE(seedBooking(env, existing) > 0);

        auto res = env.service.createBooking(1, 1, shiftDays(t0, 4), shiftDays(t0, 6));
        REQUIRE(res.ok);
    }

    SECTION("Creates a booking on valid input") {
        int before = env.service.GetBookingsCount();
        auto res = env.service.createBooking(1, 1, start, end);
        REQUIRE(res.ok);
        REQUIRE(env.service.GetBookingsCount() == before + 1);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].itemId == 1);
        REQUIRE(mine[0].startDate == start);
        REQUIRE(mine[0].endDate == end);
        REQUIRE(mine[0].status == BookingStatus::Reserved);
    }

    SECTION("Ignores cancelled bookings when checking busy dates") {
        Booking cancelled = makeBooking(1, 1, 2, start, end, BookingStatus::Cancelled);
        REQUIRE(seedBooking(env, cancelled) > 0);

        auto res = env.service.createBooking(1, 1, start, end);
        REQUIRE(res.ok);
    }
}

TEST_CASE("BookingService::findShortBookingsOfItem", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;
    const std::string start = shiftDays(t0, 1);
    const std::string end = shiftDays(t0, 3);

    SECTION("Returns empty for non-positive item id") {
        auto res = env.service.findShortBookingsOfItem(0);
        REQUIRE(res.empty());
        auto res2 = env.service.findShortBookingsOfItem(-5);
        REQUIRE(res2.empty());
    }

    SECTION("Refreshes item and returns its bookings") {
        Booking b = makeBooking(1, 1, 2, start, end, BookingStatus::Reserved);
        seedBooking(env, b);
        auto res = env.service.findShortBookingsOfItem(1);
        REQUIRE(res.size() == 1);
        REQUIRE(res[0].startDate == start);
        REQUIRE(res[0].endDate == end);
        REQUIRE(res[0].status == BookingStatus::Reserved);
    }

    SECTION("Returns empty for an item with no bookings") {
        auto res = env.service.findShortBookingsOfItem(1);
        REQUIRE(res.empty());
    }
}

TEST_CASE("BookingService::GetBookingsCount reflects busy bookings", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;
    REQUIRE(env.service.GetBookingsCount() == 0);

    seedBooking(env,
                makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved));
    REQUIRE(env.service.GetBookingsCount() == 1);

    seedBooking(env,
                makeBooking(1, 1, 2, shiftDays(t0, 5), shiftDays(t0, 7), BookingStatus::Active));
    REQUIRE(env.service.GetBookingsCount() == 2);

    // Cancelled bookings are not "busy".
    seedBooking(
        env, makeBooking(1, 1, 2, shiftDays(t0, 9), shiftDays(t0, 10), BookingStatus::Cancelled));
    REQUIRE(env.service.GetBookingsCount() == 2);
}

TEST_CASE("BookingService loadBooking access checks via cancel", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;
    Booking b = makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
    int id = seedBooking(env, b);
    REQUIRE(id > 0);

    SECTION("Rejects non-positive booking id") {
        auto res = env.service.cancel(1, 0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid booking id");
    }

    SECTION("Rejects unknown booking") {
        auto res = env.service.cancel(1, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking not found");
    }

    SECTION("Rejects a user with no relation to the booking (borrowerOnly=false path)") {
        seedUser(env.db, 3, "carol");
        auto res = env.service.cancel(3, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You don't have access to this booking");
    }

    SECTION("pickup rejects an owner (borrowerOnly=true)") {
        auto res = env.service.pickup(2, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You don't have access to this booking");
    }

    SECTION("pickup rejects an unrelated user (borrowerOnly=true)") {
        seedUser(env.db, 3, "carol");
        auto res = env.service.pickup(3, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You don't have access to this booking");
    }
}

TEST_CASE("BookingService::pickup", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects unknown booking id") {
        auto res = env.service.pickup(1, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking not found");
    }

    SECTION("Picks up a reserved booking whose start date is today") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Reserved);
        int id = seedBooking(env, b);
        REQUIRE(id > 0);

        auto res = env.service.pickup(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Active);
    }

    SECTION("Rejects pickup when state does not allow it (already active)") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Active);
        int id = seedBooking(env, b);
        auto res = env.service.pickup(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be picked up");
    }

    SECTION("Rejects pickup of a cancelled booking") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 2), BookingStatus::Cancelled);
        int id = seedBooking(env, b);
        auto res = env.service.pickup(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be picked up");
    }

    SECTION("Rejects pickup before the start date") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 2), shiftDays(t0, 4), BookingStatus::Reserved);
        int id = seedBooking(env, b);
        auto res = env.service.pickup(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be picked up");
    }
}

TEST_CASE("BookingService::returnBooking", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects unknown booking id") {
        auto res = env.service.returnBooking(1, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking not found");
    }

    SECTION("Rejects returning a reserved booking") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
        int id = seedBooking(env, b);
        auto res = env.service.returnBooking(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be returned");
    }

    SECTION("Returns an active booking on time") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Active);
        int id = seedBooking(env, b);

        auto res = env.service.returnBooking(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Returned);
        REQUIRE(found->returnedAt.has_value());
        REQUIRE(found->amount.has_value());
        REQUIRE(found->amount.value() == Approx(100.0).margin(0.01));
    }

    SECTION("Returns an overdue-aware active booking after end date") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Active);
        int id = seedBooking(env, b);

        auto res = env.service.returnBooking(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Returned);
        REQUIRE(found->amount.value() == Approx(500.0).margin(0.01));
    }

    SECTION("Returns an already-overdue booking") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Overdue);
        int id = seedBooking(env, b);

        auto res = env.service.returnBooking(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Returned);
    }

    SECTION("Rejects returning an already-returned booking") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Returned);
        int id = seedBooking(env, b);
        auto res = env.service.returnBooking(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be returned");
    }
}

TEST_CASE("BookingService::cancel", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects unknown booking id") {
        auto res = env.service.cancel(1, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking not found");
    }

    SECTION("Cancels a reserved booking by the borrower") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
        int id = seedBooking(env, b);

        auto res = env.service.cancel(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
        auto incoming = env.service.findIncomingBookings(2);
        REQUIRE(incoming.size() == 1);
        REQUIRE_FALSE(incoming[0].notice.empty());
    }

    SECTION("Cancels a reserved booking by the owner") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
        int id = seedBooking(env, b);

        auto res = env.service.cancel(2, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE_FALSE(mine[0].notice.empty());
    }

    SECTION("Rejects cancelling an active booking (cannot cancel)") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Active);
        int id = seedBooking(env, b);
        auto res = env.service.cancel(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be cancelled");
    }

    SECTION("Rejects cancelling an already-cancelled booking") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Cancelled);
        int id = seedBooking(env, b);
        auto res = env.service.cancel(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be cancelled");
    }

    SECTION("Settles & rejects cancel of a reserved booking past its end date") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Reserved);
        int id = seedBooking(env, b);

        auto res = env.service.cancel(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking cannot be cancelled");

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
        REQUIRE(found->amount.has_value());
        REQUIRE(found->amount.value() == Approx(75.0).margin(0.01));
    }
}

TEST_CASE("BookingService::pay", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects unknown booking id") {
        auto res = env.service.pay(1, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Booking not found");
    }

    SECTION("Rejects paying for a non-cancelled booking") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
        int id = seedBooking(env, b);
        auto res = env.service.pay(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Nothing to pay");
    }

    SECTION("Rejects paying a cancelled booking with no amount") {
        Booking b{};
        b.itemId = 1;
        b.borrowerId = 1;
        b.ownerId = 2;
        b.startDate = shiftDays(t0, 1);
        b.endDate = shiftDays(t0, 3);
        b.status = BookingStatus::Cancelled;
        b.paid = false;
        int id = seedBooking(env, b);
        auto res = env.service.pay(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Nothing to pay");
    }

    SECTION("Rejects paying an already-paid booking") {
        Booking b{};
        b.itemId = 1;
        b.borrowerId = 1;
        b.ownerId = 2;
        b.startDate = shiftDays(t0, 1);
        b.endDate = shiftDays(t0, 3);
        b.status = BookingStatus::Cancelled;
        b.amount = 100.0;
        b.paid = true;
        int id = seedBooking(env, b);
        auto res = env.service.pay(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Nothing to pay");
    }

    SECTION("Pays a cancelled booking with a positive outstanding amount") {
        Booking b{};
        b.itemId = 1;
        b.borrowerId = 1;
        b.ownerId = 2;
        b.startDate = shiftDays(t0, 1);
        b.endDate = shiftDays(t0, 3);
        b.status = BookingStatus::Cancelled;
        b.amount = 100.0;
        b.paid = false;
        int id = env.bookings.insertBooking(b);
        env.bookings.settleUncollected(id, 100.0);

        auto res = env.service.pay(1, id);
        REQUIRE(res.ok);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->paid == true);
    }
}

TEST_CASE("BookingService::findMyBookings and findIncomingBookings", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Returns empty for non-positive user id") {
        REQUIRE(env.service.findMyBookings(0).empty());
        REQUIRE(env.service.findMyBookings(-1).empty());
        REQUIRE(env.service.findIncomingBookings(0).empty());
        REQUIRE(env.service.findIncomingBookings(-1).empty());
    }

    SECTION("Returns empty when there are no bookings") {
        REQUIRE(env.service.findMyBookings(1).empty());
        REQUIRE(env.service.findIncomingBookings(2).empty());
    }

    SECTION("Returns borrower's bookings and owner's incoming bookings") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved);
        seedBooking(env, b);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].itemId == 1);
        REQUIRE_FALSE(mine[0].username.empty());
        REQUIRE(mine[0].canCancel == true);
        REQUIRE(mine[0].canPickup == false);
        REQUIRE(mine[0].canReturn == false);

        auto incoming = env.service.findIncomingBookings(2);
        REQUIRE(incoming.size() == 1);
        REQUIRE(incoming[0].itemId == 1);
        REQUIRE_FALSE(incoming[0].username.empty());
        REQUIRE(incoming[0].canPickup == false);
        REQUIRE(incoming[0].canReturn == false);
        REQUIRE(incoming[0].canPay == false);
        REQUIRE(incoming[0].canCancel == true);
    }

    SECTION("De-duplicates item refresh across multiple bookings of same item") {
        seedBooking(
            env, makeBooking(1, 1, 2, shiftDays(t0, 1), shiftDays(t0, 2), BookingStatus::Reserved));
        seedBooking(
            env, makeBooking(1, 1, 2, shiftDays(t0, 5), shiftDays(t0, 6), BookingStatus::Reserved));
        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 2);
    }
}

TEST_CASE("BookingService settles and refreshes via findMyBookings", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Reserved booking past its end date is settled to Cancelled") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Reserved);
        seedBooking(env, b);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].status == BookingStatus::Cancelled);
        REQUIRE(mine[0].billFrozen == true);
        REQUIRE(mine[0].paid == false);
        REQUIRE(mine[0].amount > 0);
        REQUIRE_FALSE(mine[0].notice.empty());

        REQUIRE(mine[0].canPay == true);
    }

    SECTION("Active booking past its end date becomes Overdue on present") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Active);
        seedBooking(env, b);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].status == BookingStatus::Overdue);
    }

    SECTION("Active booking not yet past end date stays Active and can be returned") {
        Booking b = makeBooking(1, 1, 2, t0, shiftDays(t0, 2), BookingStatus::Active);
        seedBooking(env, b);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].status == BookingStatus::Active);
        REQUIRE(mine[0].canReturn == true);
    }

    SECTION("Reserved booking still in the future stays Reserved and can be cancelled") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, 2), shiftDays(t0, 4), BookingStatus::Reserved);
        seedBooking(env, b);

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].status == BookingStatus::Reserved);
        REQUIRE(mine[0].canCancel == true);
        REQUIRE(mine[0].canPay == false);
    }

    SECTION("Settled booking bill is frozen — subsequent present keeps amount") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Reserved);
        int id = seedBooking(env, b);

        auto first = env.service.findMyBookings(1);
        REQUIRE(first.size() == 1);
        double amountAfterSettle = first[0].amount;
        REQUIRE(amountAfterSettle > 0);

        auto second = env.service.findMyBookings(1);
        REQUIRE(second.size() == 1);
        REQUIRE(second[0].amount == amountAfterSettle);
        REQUIRE(second[0].billFrozen == true);
    }
}

TEST_CASE("BookingService::refreshItem handles overdue chains", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Overdue active booking cancels a reserved booking entirely in the past") {
        seedBooking(
            env, makeBooking(1, 1, 2, shiftDays(t0, -5), shiftDays(t0, -1), BookingStatus::Active));

        Booking next = makeBooking(1, 1, 2, shiftDays(t0, -1), t0, BookingStatus::Reserved);
        int nextId = seedBooking(env, next);

        env.service.findShortBookingsOfItem(1);

        auto found = env.bookings.findBookingById(nextId);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
    }

    SECTION("Overdue active booking moves a future reserved booking forward to tomorrow") {
        seedBooking(
            env, makeBooking(1, 1, 2, shiftDays(t0, -5), shiftDays(t0, -1), BookingStatus::Active));

        Booking next = makeBooking(1, 1, 2, t0, shiftDays(t0, 5), BookingStatus::Reserved);
        int nextId = seedBooking(env, next);

        env.service.findShortBookingsOfItem(1);

        auto found = env.bookings.findBookingById(nextId);
        REQUIRE(found.has_value());
        REQUIRE(found->startDate == share::tomorrow());
        REQUIRE(found->endDate == shiftDays(t0, 5));
        auto mine = env.service.findMyBookings(1);
        bool hasNotice = false;
        for (const auto& b : mine) {
            if (b.id == nextId && !b.notice.empty()) hasNotice = true;
        }
        REQUIRE(hasNotice);
    }

    SECTION("Overdue active booking leaves a reserved booking already starting tomorrow") {
        seedBooking(
            env, makeBooking(1, 1, 2, shiftDays(t0, -5), shiftDays(t0, -1), BookingStatus::Active));

        Booking next =
            makeBooking(1, 1, 2, share::tomorrow(), shiftDays(t0, 5), BookingStatus::Reserved);
        int nextId = seedBooking(env, next);

        env.service.findShortBookingsOfItem(1);

        auto found = env.bookings.findBookingById(nextId);
        REQUIRE(found.has_value());
        REQUIRE(found->startDate == share::tomorrow());
        REQUIRE(found->status == BookingStatus::Reserved);
    }

    SECTION("No overdue => reserved bookings past end are settled (uncollected)") {
        Booking b =
            makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Reserved);
        int id = seedBooking(env, b);

        env.service.findShortBookingsOfItem(1);

        auto found = env.bookings.findBookingById(id);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
        REQUIRE(found->amount.has_value());
        REQUIRE(found->amount.value() > 0);
    }

    SECTION("Non-positive item id is a no-op") {
        env.service.refreshItem(0);
        env.service.refreshItem(-7);
        REQUIRE(env.service.GetBookingsCount() == 0);
    }
}

TEST_CASE("BookingService::clearNotices", "[booking][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects non-positive user id") {
        auto res = env.service.clearNotices(0, {1});
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Not logged in");
    }

    SECTION("Succeeds and clears notices for given booking ids") {
        seedBooking(env, makeBooking(1, 1, 2, shiftDays(t0, -3), shiftDays(t0, -1),
                                     BookingStatus::Reserved));

        auto mine = env.service.findMyBookings(1);
        REQUIRE(mine.size() == 1);

        std::vector<int> ids{mine[0].id};
        auto res = env.service.clearNotices(1, ids);
        REQUIRE(res.ok);

        auto after = env.service.findMyBookings(1);
        REQUIRE(after.size() == 1);
    }

    SECTION("Succeeds with an empty list") {
        auto res = env.service.clearNotices(1, {});
        REQUIRE(res.ok);
    }
}