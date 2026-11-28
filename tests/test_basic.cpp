#include <gtest/gtest.h>

#include "game.hpp"
#include "deck.hpp"
#include "gui_cards.hpp"
#include "gui_prompt.hpp"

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

TEST(GuiPrompt, ParsesCards) {
    const ParsedPrompt prompt = parsePrompt(
        "\nChoose a card to draft.\n"
        "  [A] The Bungle Bungles (1), Western Australia | Leaves | - | Indigenous Culture\n"
        "  [B] The Pinnacles (1), Western Australia | - | Kangaroos | Sightseeing\n"
        "Type a card letter or symbol: ");
    ASSERT_EQ(prompt.kind, PromptKind::Cards);
    ASSERT_EQ(prompt.cards.size(), 2u);
    EXPECT_EQ(prompt.cards[0].site, 'A');
    EXPECT_EQ(prompt.cards[0].name, "The Bungle Bungles");
    EXPECT_EQ(prompt.cards[1].site, 'B');
}

TEST(GuiPrompt, ParsesNumbers) {
    const ParsedPrompt prompt = parsePrompt(
        "\nChoose one activity to score.\n"
        "  0) Skip\n"
        "  1) Bushwalking, 3 points\n"
        "Type a number: ");
    ASSERT_EQ(prompt.kind, PromptKind::Numbers);
    ASSERT_EQ(prompt.buttons.size(), 2u);
    EXPECT_EQ(prompt.buttons[0].value, "0");
    EXPECT_EQ(prompt.buttons[0].label, "Skip");
    EXPECT_EQ(prompt.buttons[1].value, "1");
    EXPECT_EQ(prompt.buttons[1].label, "Bushwalking, 3 points");
}

TEST(GuiPrompt, UnknownPrompt) {
    EXPECT_EQ(parsePrompt("Please wait.").kind, PromptKind::Unknown);
}

TEST(GuiCards, ColumnsFollowWidth) {
    EXPECT_EQ(card_layout::columnsForWidth(0), 1);
    EXPECT_EQ(card_layout::columnsForWidth(200), 1);
    EXPECT_EQ(card_layout::columnsForWidth(400), 2);
    EXPECT_EQ(card_layout::columnsForWidth(720), 4);
    EXPECT_EQ(card_layout::columnsForWidth(1200), 6);
}

TEST(GuiCards, RowsAndHeightFollowColumns) {
    EXPECT_EQ(card_layout::rowsForCount(9, 400), 5);
    EXPECT_EQ(card_layout::rowsForCount(9, 1200), 2);
    EXPECT_EQ(card_layout::heightForCount(9, 400), 1006);
}

TEST(GuiCards, HitTestFindsCard) {
    const std::vector<card_layout::Hit> hits{
        {'A', 8.0, 8.0, 168.0, 190.0},
        {'B', 184.0, 8.0, 168.0, 190.0},
    };
    ASSERT_NE(card_layout::hitTest(hits, 20.0, 20.0), nullptr);
    EXPECT_EQ(card_layout::hitTest(hits, 20.0, 20.0)->site, 'A');
    EXPECT_EQ(card_layout::hitTest(hits, 200.0, 20.0)->site, 'B');
    EXPECT_EQ(card_layout::hitTest(hits, 360.0, 20.0), nullptr);
    EXPECT_EQ(card_layout::hitTest(hits, 20.0, 210.0), nullptr);
}
