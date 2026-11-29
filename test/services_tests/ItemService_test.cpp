#include "ItemService.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <limits>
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

std::string catName(ItemCategory c) {
    return itemCategoryToString(c);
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

int seedItem(ItemRepository& repo, int ownerId, const std::string& title,
             ItemCategory category = ItemCategory::Tools, const std::string& city = "Moscow",
             double pricePerDay = 100.0) {
    Item it{};
    it.ownerId = ownerId;
    it.title = title;
    it.category = category;
    it.city = city;
    it.pricePerDay = pricePerDay;
    it.createdAt = share::today();
    return repo.insertItem(it);
}

void softDelete(Database& db, int itemId) {
    db.exec("UPDATE items SET is_deleted = 1 WHERE id = " + std::to_string(itemId) + ";");
}

Booking makeBooking(int itemId, int borrowerId, const std::string& start, const std::string& end,
                    BookingStatus status) {
    Booking b{};
    b.itemId = itemId;
    b.borrowerId = borrowerId;
    b.startDate = start;
    b.endDate = end;
    b.status = status;
    b.createdAt = share::today();
    b.pricePerDay = 100.0;
    b.paid = false;
    return b;
}

struct Env {
    Database db;
    ItemRepository items;
    BookingRepository bookings;
    ItemService service;
    std::string today;

    Env()
        : db(":memory:"),
          items(db),
          bookings(db),
          service(items, bookings, db),
          today(share::today()) {
        initSchema(db);
        seedUser(db, 1, "alice");
        seedUser(db, 2, "bob");
    }
};

}  // namespace

TEST_CASE("ItemService::findUserItems", "[item][service]") {
    Env env;
    int i1 = seedItem(env.items, 2, "Drill");
    int i2 = seedItem(env.items, 2, "Hammer");
    seedItem(env.items, 1, "Saw");

    SECTION("Returns empty for non-positive user id") {
        REQUIRE(env.service.findUserItems(0).empty());
        REQUIRE(env.service.findUserItems(-1).empty());
    }

    SECTION("Returns only the user's non-deleted items") {
        auto res = env.service.findUserItems(2);
        REQUIRE(res.size() == 2);
        std::vector<std::string> titles{res[0].title, res[1].title};
        REQUIRE(std::find(titles.begin(), titles.end(), "Drill") != titles.end());
        REQUIRE(std::find(titles.begin(), titles.end(), "Hammer") != titles.end());
        REQUIRE(std::find(titles.begin(), titles.end(), "Saw") == titles.end());
    }

    SECTION("Excludes soft-deleted items") {
        softDelete(env.db, i1);
        auto res = env.service.findUserItems(2);
        REQUIRE(res.size() == 1);
        REQUIRE(res[0].title == "Hammer");
    }

    SECTION("Returns empty for a user with no items") {
        REQUIRE(env.service.findUserItems(999).empty());
    }

    (void)i2;
}

TEST_CASE("ItemService::findItemInfo", "[item][service]") {
    Env env;
    int id = seedItem(env.items, 2, "Drill", ItemCategory::Tools, "Moscow", 150.0);

    SECTION("Returns nullopt for non-positive item id") {
        REQUIRE_FALSE(env.service.findItemInfo(0).has_value());
        REQUIRE_FALSE(env.service.findItemInfo(-3).has_value());
    }

    SECTION("Returns nullopt for an unknown item") {
        REQUIRE_FALSE(env.service.findItemInfo(999).has_value());
    }

    SECTION("Returns the item on a valid id") {
        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->id == id);
        REQUIRE(it->ownerId == 2);
        REQUIRE(it->title == "Drill");
        REQUIRE(it->category == ItemCategory::Tools);
        REQUIRE(it->city == "Moscow");
        REQUIRE(it->pricePerDay == Approx(150.0));
        REQUIRE(it->isDeleted == false);
    }

    SECTION("Still returns a soft-deleted item (findItemById does not filter)") {
        softDelete(env.db, id);
        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == true);
    }
}

TEST_CASE("ItemService::getCategories", "[item][service]") {
    Env env;
    auto cats = env.service.getCategories();
    REQUIRE(cats.size() == 9);
    REQUIRE(cats[0] == itemCategoryToString(ItemCategory::Electronics));
    REQUIRE(cats[1] == itemCategoryToString(ItemCategory::Toys));
    REQUIRE(cats[2] == itemCategoryToString(ItemCategory::ForKitchen));
    REQUIRE(cats[3] == itemCategoryToString(ItemCategory::Sports));
    REQUIRE(cats[4] == itemCategoryToString(ItemCategory::Books));
    REQUIRE(cats[5] == itemCategoryToString(ItemCategory::Leisure));
    REQUIRE(cats[6] == itemCategoryToString(ItemCategory::Tools));
    REQUIRE(cats[7] == itemCategoryToString(ItemCategory::Services));
    REQUIRE(cats[8] == itemCategoryToString(ItemCategory::Other));
}

TEST_CASE("ItemService::availability", "[item][service]") {
    Env env;
    const std::string t0 = env.today;
    int id = seedItem(env.items, 2, "Drill");

    SECTION("Free when there are no bookings") {
        REQUIRE(env.service.availability(id) == "free");
    }

    SECTION("Busy when a Reserved booking exists") {
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved));
        REQUIRE(env.service.availability(id) == "busy");
    }

    SECTION("Busy when an Active booking exists") {
        env.bookings.insertBooking(makeBooking(id, 1, t0, shiftDays(t0, 2), BookingStatus::Active));
        REQUIRE(env.service.availability(id) == "busy");
    }

    SECTION("Busy when an Overdue booking exists") {
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Overdue));
        REQUIRE(env.service.availability(id) == "busy");
    }

    SECTION("Free when only a Returned booking exists") {
        int bookingId = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Returned));
        env.bookings.updateBookingStatus(bookingId, "returned");
        REQUIRE(env.service.availability(id) == "free");
    }

    SECTION("Free when only a Cancelled booking exists") {
        int bookingId = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Cancelled));
        env.bookings.updateBookingStatus(bookingId, "cancelled");
        REQUIRE(env.service.availability(id) == "free");
    }

    SECTION("Busy if any booking is busy even when others are not") {
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Returned));
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved));
        REQUIRE(env.service.availability(id) == "busy");
    }
}

TEST_CASE("ItemService::addItem", "[item][service]") {
    Env env;

    SECTION("Rejects non-positive owner id") {
        auto res = env.service.addItem(0, "Drill", "desc", "tools", "Moscow", 100.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid owner id");
    }

    SECTION("Rejects invalid category string") {
        auto res = env.service.addItem(2, "Drill", "desc", "not-a-category", "Moscow", 100.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid category");
    }

    SECTION("Rejects empty title") {
        auto res = env.service.addItem(2, "", "desc", "tools", "Moscow", 100.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Title cannot be empty");
    }

    SECTION("Rejects title longer than 100 characters") {
        std::string longTitle(101, 'x');
        auto res = env.service.addItem(2, longTitle, "desc", "tools", "Moscow", 100.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Title is too long (max 100 characters)");
    }

    SECTION("Accepts title of exactly 100 characters") {
        std::string title(100, 'x');
        auto res = env.service.addItem(2, title, "desc", "tools", "Moscow", 100.0);
        REQUIRE(res.ok);
        REQUIRE(res.id > 0);
    }

    SECTION("Rejects blank city (whitespace only)") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "   ", 100.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "City cannot be empty");
    }

    SECTION("Rejects non-positive price") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "Moscow", 0.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rejects negative price") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "Moscow", -5.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rejects non-finite price (infinity)") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "Moscow",
                                       std::numeric_limits<double>::infinity());
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rejects non-finite price (NaN)") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "Moscow", std::nan(""));
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rounds price to 2 decimals on insert") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "Moscow", 100.005);
        REQUIRE(res.ok);
        auto it = env.service.findItemInfo(res.id);
        REQUIRE(it.has_value());
        REQUIRE(it->pricePerDay == Approx(100.01).margin(0.001));
    }

    SECTION("Normalizes city: first letter upper, rest lower, trimmed") {
        auto res = env.service.addItem(2, "Drill", "desc", "tools", "  sAiNt  pEtErSbUrG  ", 100.0);
        REQUIRE(res.ok);
        auto it = env.service.findItemInfo(res.id);
        REQUIRE(it.has_value());
        REQUIRE(it->city == "Saint  petersburg");
    }

    SECTION("Creates an item on valid input and returns its id") {
        auto res = env.service.addItem(2, "Drill", "A power drill", "tools", "Moscow", 150.0);
        REQUIRE(res.ok);
        REQUIRE(res.id > 0);

        auto it = env.service.findItemInfo(res.id);
        REQUIRE(it.has_value());
        REQUIRE(it->ownerId == 2);
        REQUIRE(it->title == "Drill");
        REQUIRE(it->description == "A power drill");
        REQUIRE(it->category == ItemCategory::Tools);
        REQUIRE(it->city == "Moscow");
        REQUIRE(it->pricePerDay == Approx(150.0));
        REQUIRE(it->createdAt == env.today);
        REQUIRE(it->isDeleted == false);
    }

    SECTION("New item is visible to the owner via findUserItems") {
        env.service.addItem(2, "Drill", "desc", "tools", "Moscow", 100.0);
        auto mine = env.service.findUserItems(2);
        REQUIRE(mine.size() == 1);
        REQUIRE(mine[0].title == "Drill");
    }
}

TEST_CASE("ItemService::editItem", "[item][service]") {
    Env env;
    int id = seedItem(env.items, 2, "Drill", ItemCategory::Tools, "Moscow", 100.0);

    SECTION("Rejects non-positive item id") {
        auto res = env.service.editItem(2, 0, "Saw", "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid item id");
    }

    SECTION("Rejects unknown item") {
        auto res = env.service.editItem(2, 999, "Saw", "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects soft-deleted item") {
        softDelete(env.db, id);
        auto res = env.service.editItem(2, id, "Saw", "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects a user who is not the owner") {
        auto res = env.service.editItem(1, id, "Saw", "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You don't have access to this item");
    }

    SECTION("Rejects invalid category") {
        auto res = env.service.editItem(2, id, "Saw", "d", "nope", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid category");
    }

    SECTION("Rejects empty title") {
        auto res = env.service.editItem(2, id, "", "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Title cannot be empty");
    }

    SECTION("Rejects title too long") {
        std::string longTitle(101, 'y');
        auto res = env.service.editItem(2, id, longTitle, "d", "tools", "Moscow", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Title is too long (max 100 characters)");
    }

    SECTION("Rejects blank city") {
        auto res = env.service.editItem(2, id, "Saw", "d", "tools", "  ", 50.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "City cannot be empty");
    }

    SECTION("Rejects non-positive price") {
        auto res = env.service.editItem(2, id, "Saw", "d", "tools", "Moscow", 0.0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rejects NaN price") {
        auto res = env.service.editItem(2, id, "Saw", "d", "tools", "Moscow", std::nan(""));
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Price per day must be a positive number");
    }

    SECTION("Rounds price to 2 decimals on edit") {
        auto res = env.service.editItem(2, id, "Saw", "d", "tools", "Moscow", 50.004);
        REQUIRE(res.ok);
        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->pricePerDay == Approx(50.0).margin(0.001));
    }

    SECTION("Updates all fields and normalizes city on success") {
        auto res =
            env.service.editItem(2, id, "  Hammer ", "new desc", "books", "  nEw  yOrK  ", 75.5);
        REQUIRE(res.ok);

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->title == "  Hammer ");
        REQUIRE(it->description == "new desc");
        REQUIRE(it->category == ItemCategory::Books);
        REQUIRE(it->city == "New  york");
        REQUIRE(it->pricePerDay == Approx(75.5));
        REQUIRE(it->ownerId == 2);
    }

    SECTION("Edit by the actual owner succeeds") {
        auto res = env.service.editItem(2, id, "Drill Pro", "d", "tools", "Moscow", 120.0);
        REQUIRE(res.ok);
        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->title == "Drill Pro");
        REQUIRE(it->pricePerDay == Approx(120.0));
    }
}

TEST_CASE("ItemService::deleteItem", "[item][service]") {
    Env env;
    const std::string t0 = env.today;

    SECTION("Rejects non-positive item id") {
        auto res = env.service.deleteItem(2, 0);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid item id");
    }

    SECTION("Rejects unknown item") {
        auto res = env.service.deleteItem(2, 999);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects soft-deleted item") {
        int id = seedItem(env.items, 2, "Drill");
        softDelete(env.db, id);
        auto res = env.service.deleteItem(2, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Item not found");
    }

    SECTION("Rejects a user who is not the owner") {
        int id = seedItem(env.items, 2, "Drill");
        auto res = env.service.deleteItem(1, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "You don't have access to this item");
    }

    SECTION("Rejects when an Active booking exists (item with borrower)") {
        int id = seedItem(env.items, 2, "Drill");
        int bookingId = env.bookings.insertBooking(
            makeBooking(id, 1, t0, shiftDays(t0, 2), BookingStatus::Active));
        env.bookings.updateBookingStatus(bookingId, "active");

        auto res = env.service.deleteItem(2, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Failed to delete item: Item is still with the borrower");

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == false);
    }

    SECTION("Rejects when an Overdue booking exists") {
        int id = seedItem(env.items, 2, "Drill");
        int bookingId = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Overdue));
        env.bookings.updateBookingStatus(bookingId, "overdue");

        auto res = env.service.deleteItem(2, id);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Failed to delete item: Item is still with the borrower");

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == false);
    }

    SECTION("Cancels Reserved bookings and sets a notice, then deletes the item") {
        int id = seedItem(env.items, 2, "Drill");
        int bid = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 1), shiftDays(t0, 3), BookingStatus::Reserved));

        auto res = env.service.deleteItem(2, id);
        REQUIRE(res.ok);

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == true);

        auto found = env.bookings.findBookingById(bid);
        REQUIRE(found.has_value());
        REQUIRE(found->status == BookingStatus::Cancelled);
    }

    SECTION("Succeeds when only non-busy bookings exist (Returned/Cancelled)") {
        int id = seedItem(env.items, 2, "Drill");
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -3), shiftDays(t0, -1), BookingStatus::Returned));
        env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, -5), shiftDays(t0, -4), BookingStatus::Cancelled));

        auto res = env.service.deleteItem(2, id);
        REQUIRE(res.ok);

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == true);
    }

    SECTION("Succeeds on an item with no bookings") {
        int id = seedItem(env.items, 2, "Drill");
        auto res = env.service.deleteItem(2, id);
        REQUIRE(res.ok);

        auto it = env.service.findItemInfo(id);
        REQUIRE(it.has_value());
        REQUIRE(it->isDeleted == true);

        REQUIRE(env.service.findUserItems(2).empty());
    }

    SECTION("Cancels each of multiple Reserved bookings atomically") {
        int id = seedItem(env.items, 2, "Drill");
        int b1 = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 1), shiftDays(t0, 2), BookingStatus::Reserved));
        int b2 = env.bookings.insertBooking(
            makeBooking(id, 1, shiftDays(t0, 5), shiftDays(t0, 6), BookingStatus::Reserved));

        auto res = env.service.deleteItem(2, id);
        REQUIRE(res.ok);

        REQUIRE(env.bookings.findBookingById(b1)->status == BookingStatus::Cancelled);
        REQUIRE(env.bookings.findBookingById(b2)->status == BookingStatus::Cancelled);
    }
}

TEST_CASE("ItemService::getCities", "[item][service]") {
    Env env;

    SECTION("Returns empty when there are no items") {
        REQUIRE(env.service.getCities().empty());
    }

    SECTION("Normalizes, deduplicates and sorts cities") {
        seedItem(env.items, 2, "A", ItemCategory::Tools, "moscow", 10.0);
        seedItem(env.items, 2, "B", ItemCategory::Tools, "  MOSCOW  ", 10.0);
        seedItem(env.items, 2, "C", ItemCategory::Tools, "saint petersburg", 10.0);
        seedItem(env.items, 2, "D", ItemCategory::Tools, "kazan", 10.0);

        auto cities = env.service.getCities();
        REQUIRE(cities.size() == 3);
        REQUIRE(cities[0] == "Kazan");
        REQUIRE(cities[1] == "Moscow");
        REQUIRE(cities[2] == "Saint petersburg");
    }

    SECTION("Skips empty / blank-only cities") {
        env.db.exec(
            "INSERT INTO items (owner_id, title, category, city, price_per_day) "
            "VALUES (2, 'X', 'tools', '', 10);");
        env.db.exec(
            "INSERT INTO items (owner_id, title, category, city, price_per_day) "
            "VALUES (2, 'Y', 'tools', '   ', 10);");
        seedItem(env.items, 2, "Z", ItemCategory::Tools, "Moscow", 10.0);

        auto cities = env.service.getCities();
        REQUIRE(cities.size() == 1);
        REQUIRE(cities[0] == "Moscow");
    }

    SECTION("Does not include cities from soft-deleted items") {
        int id = seedItem(env.items, 2, "A", ItemCategory::Tools, "Moscow", 10.0);
        softDelete(env.db, id);
        seedItem(env.items, 2, "B", ItemCategory::Tools, "Kazan", 10.0);

        auto cities = env.service.getCities();
        REQUIRE(cities.size() == 1);
        REQUIRE(cities[0] == "Kazan");
    }
}

TEST_CASE("ItemService::searchItems", "[item][service]") {
    Env env;
    for (int i = 0; i < 18; ++i) {
        seedItem(env.items, 2, "Drill " + std::to_string(i), ItemCategory::Tools, "Moscow",
                 10.0 + i);
    }
    seedItem(env.items, 2, "Hammer", ItemCategory::Tools, "Kazan", 5.0);

    std::vector<ItemShort> out;
    int pages = -1;

    SECTION("Rejects non-positive user id") {
        auto res = env.service.searchItems(0, "", "", "", 1, out, pages);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Not logged in");
        REQUIRE(out.empty());
        REQUIRE(pages == 0);
    }

    SECTION("Rejects page < 1") {
        auto res = env.service.searchItems(1, "", "", "", 0, out, pages);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid page");
    }

    SECTION("Rejects page beyond the overflow guard") {
        int huge = std::numeric_limits<int>::max() / 15 + 1;
        auto res = env.service.searchItems(1, "", "", "", huge, out, pages);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid page");
    }

    SECTION("Rejects when both category and title are given") {
        auto res =
            env.service.searchItems(1, "", catName(ItemCategory::Tools), "Drill", 1, out, pages);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Choose a category or a title");
    }

    SECTION("Rejects invalid category string") {
        auto res = env.service.searchItems(1, "", "nope", "", 1, out, pages);
        REQUIRE_FALSE(res.ok);
        REQUIRE(res.message == "Invalid category");
    }

    SECTION("Category filter returns matching items, paginated") {
        auto res = env.service.searchItems(1, "", catName(ItemCategory::Tools), "", 1, out, pages);
        REQUIRE(res.ok);
        REQUIRE(out.size() == 15);
        REQUIRE(pages == 2);

        std::vector<ItemShort> page2;
        int pages2 = 0;
        auto res2 =
            env.service.searchItems(1, "", catName(ItemCategory::Tools), "", 2, page2, pages2);
        REQUIRE(res2.ok);
        REQUIRE(page2.size() == 4);
        REQUIRE(pages2 == 2);
    }

    SECTION("Empty filters return all items for the page") {
        auto res = env.service.searchItems(1, "", "", "", 1, out, pages);
        REQUIRE(res.ok);
        REQUIRE(out.size() == 15);
        REQUIRE(pages == 2);
    }

    SECTION("City filter narrows results") {
        std::vector<ItemShort> kazan;
        int kpages = 0;
        auto res = env.service.searchItems(1, "kazan", "", "", 1, kazan, kpages);
        REQUIRE(res.ok);
        REQUIRE(kazan.size() == 1);
        REQUIRE(kazan[0].title == "Hammer");
        REQUIRE(kpages == 1);
    }

    SECTION("City filter is case-insensitive via normalization") {
        std::vector<ItemShort> out2;
        int p2 = 0;
        auto res = env.service.searchItems(1, "  KAZAN  ", "", "", 1, out2, p2);
        REQUIRE(res.ok);
        REQUIRE(out2.size() == 1);
        REQUIRE(out2[0].title == "Hammer");
    }

    SECTION("Out-of-range page returns empty results but valid pages count") {
        auto res = env.service.searchItems(1, "", "", "", 99, out, pages);
        REQUIRE(res.ok);
        REQUIRE(out.empty());
        REQUIRE(pages == 2);
    }

    SECTION("Excludes soft-deleted items from count and results") {
        auto all = env.items.findItemByUserId(2);
        int hammerId = -1;
        for (const auto& s : all) {
            if (s.title == "Hammer") hammerId = s.id;
        }
        REQUIRE(hammerId > 0);
        softDelete(env.db, hammerId);

        std::vector<ItemShort> out2;
        int p2 = 0;
        auto res = env.service.searchItems(1, "kazan", "", "", 1, out2, p2);
        REQUIRE(res.ok);
        REQUIRE(out2.empty());
        REQUIRE(p2 == 0);
    }

    SECTION("Clears the output vector before filling") {
        out.push_back(ItemShort{42, "stale", "nowhere"});
        auto res = env.service.searchItems(1, "", "", "", 1, out, pages);
        REQUIRE(res.ok);
        REQUIRE(out.size() == 15);
        bool hasStale = false;
        for (const auto& s : out) {
            if (s.id == 42) hasStale = true;
        }
        REQUIRE_FALSE(hasStale);
    }
}

TEST_CASE("ItemService::GetItemsCount", "[item][service]") {
    Env env;

    SECTION("Zero when there are no items") {
        REQUIRE(env.service.GetItemsCount() == 0);
    }

    SECTION("Counts all non-deleted items across all owners") {
        seedItem(env.items, 1, "A", ItemCategory::Tools, "Moscow", 10.0);
        seedItem(env.items, 2, "B", ItemCategory::Tools, "Moscow", 10.0);
        seedItem(env.items, 2, "C", ItemCategory::Tools, "Moscow", 10.0);
        REQUIRE(env.service.GetItemsCount() == 3);
    }

    SECTION("Excludes soft-deleted items") {
        int id = seedItem(env.items, 2, "A", ItemCategory::Tools, "Moscow", 10.0);
        seedItem(env.items, 2, "B", ItemCategory::Tools, "Moscow", 10.0);
        softDelete(env.db, id);
        REQUIRE(env.service.GetItemsCount() == 1);
    }
}