#include <gtest/gtest.h>

#include "game.hpp"
#include "deck.hpp"

#include <random>
#include <sstream>
#include <string>

using namespace boomerang;

TEST(Trim, Basic) {
    EXPECT_EQ(trim("  abc  "), "abc");
    EXPECT_EQ(trim(""), "");
    EXPECT_EQ(trim("   "), "");
    EXPECT_EQ(trim("\t\nx\r\n"), "x");
}

TEST(Number, Basic) {
    EXPECT_EQ(number("42"), 42);
    EXPECT_EQ(number("  +7  "), 7);
    EXPECT_EQ(number("abc"), -1);
    EXPECT_EQ(number(""), -1);
    EXPECT_EQ(number("12a"), -1);
    EXPECT_EQ(number("+"), -1);
}

TEST(Deck, SizeAndRegions) {
    EXPECT_EQ(deck.size(), 28u);
    for (const auto& c : deck) {
        EXPECT_GE(c.region, 0);
        EXPECT_LT(c.region, (int)regions.size());
    }
}

TEST(Play, FourBotsCompletes) {
    std::mt19937 rng(12345);
    std::ostringstream log;
    std::vector<Exchange> humans;
    play(4, humans, log, rng);
    std::string out = log.str();
    EXPECT_FALSE(out.empty());
    EXPECT_NE(out.find("winner"), std::string::npos);
}
