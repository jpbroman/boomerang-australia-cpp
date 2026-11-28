#include <gtest/gtest.h>

#include "game.hpp"
#include "deck.hpp"
#include "gui_cards.hpp"
#include "gui_prompt.hpp"
#include "protocol.hpp"
#include "socket.hpp"

#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>
#include <string>
#include <vector>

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

TEST(Protocol, FrameEncodeDecode) {
    const std::string payload = "héllo ✓\n"; // length is UTF-8 bytes
    const std::string wire = encodeFrame('M', payload);
    EXPECT_EQ(wire, "M" + std::to_string(payload.size()) + "\n" + payload);

    Frame frame;
    std::size_t consumed = 0;
    ASSERT_EQ(decodeFrame(wire, frame, consumed), FrameStatus::Ok);
    EXPECT_EQ(consumed, wire.size());
    EXPECT_EQ(frame.type, 'M');
    EXPECT_EQ(frame.payload, payload);

    Frame trailing;
    ASSERT_EQ(decodeFrame(wire + "more", trailing, consumed), FrameStatus::Ok);
    EXPECT_EQ(consumed, wire.size());
    EXPECT_EQ(trailing.payload, payload);

    EXPECT_EQ(decodeFrame(wire.substr(0, 2), frame, consumed), FrameStatus::Incomplete);
    EXPECT_EQ(decodeFrame("M999999999999\nx", frame, consumed), FrameStatus::Invalid);
    EXPECT_EQ(decodeFrame("?3\nabc", frame, consumed), FrameStatus::Invalid);
    EXPECT_TRUE(encodeFrame('M', std::string(maxFrame + 1, 'x')).empty());
    EXPECT_EQ(encodeFrame('M', std::string(maxFrame, 'x')).size(),
              static_cast<std::size_t>(maxFrame) + 7);
}

TEST(Protocol, JsonEscapingRoundTrip) {
    JsonValue object = jsonObject();
    const std::string original = "line\n\"quoted\"\t✓";
    jsonSet(object, "text", jsonString(original));
    jsonSet(object, "n", jsonNumber(7));
    jsonSet(object, "flag", jsonBool(true));
    const std::string encoded = toJson(object);
    EXPECT_NE(encoded.find("\\n"), std::string::npos);
    EXPECT_NE(encoded.find("\\\""), std::string::npos);

    JsonValue decoded;
    ASSERT_TRUE(parseJson(encoded, decoded));
    const JsonValue* text = jsonMember(decoded, "text");
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(text->text, original);
    ASSERT_NE(jsonMember(decoded, "n"), nullptr);
    EXPECT_EQ(jsonMember(decoded, "n")->number, 7);
    ASSERT_NE(jsonMember(decoded, "flag"), nullptr);
    EXPECT_TRUE(jsonMember(decoded, "flag")->boolean);
    EXPECT_FALSE(parseJson("{\"broken\":}", decoded));
}

TEST(Protocol, StructuredObjectsRoundTrip) {
    const Hello hello{1, true, "web"};
    EXPECT_EQ(encodeHello(hello), R"({"v":1,"structured":true,"ui":"web"})");
    Hello decodedHello{};
    ASSERT_TRUE(decodeHello(encodeHello(hello), decodedHello));
    EXPECT_EQ(decodedHello.v, 1);
    EXPECT_TRUE(decodedHello.structured);
    EXPECT_EQ(decodedHello.ui, "web");
    EXPECT_FALSE(decodeHello(R"({"v":2,"structured":true,"ui":"web"})", decodedHello));
    EXPECT_FALSE(decodeHello(R"({"v":1,"structured":false,"ui":"web"})", decodedHello));

    const Message message{"Connected as Player 0.\n"};
    EXPECT_EQ(encodeMessage(message), R"({"kind":"message","text":"Connected as Player 0.\n"})");
    Message decodedMessage;
    ASSERT_TRUE(decodeMessage(encodeMessage(message), decodedMessage));
    EXPECT_EQ(decodedMessage.text, message.text);

    Prompt prompt;
    prompt.id = "p1";
    prompt.title = "Choose a card to draft.";
    prompt.mode = PromptMode::Cards;
    prompt.allowText = true;
    Choice choice;
    choice.id = "A";
    choice.label = "The Bungle Bungles";
    choice.attributes = {{"Number", "1"},
                         {"Region", "Western Australia"},
                         {"Collection", "Leaves"},
                         {"Animal", "-"},
                         {"Activity", "Indigenous Culture"}};
    prompt.choices.push_back(choice);
    const std::string encodedPrompt = encodePrompt(prompt);
    EXPECT_NE(encodedPrompt.find("\"mode\":\"cards\""), std::string::npos);
    EXPECT_NE(encodedPrompt.find("\"kind\":\"prompt\""), std::string::npos);
    Prompt decodedPrompt;
    ASSERT_TRUE(decodePrompt(encodedPrompt, decodedPrompt));
    EXPECT_EQ(decodedPrompt.id, "p1");
    EXPECT_EQ(decodedPrompt.title, prompt.title);
    EXPECT_EQ(decodedPrompt.mode, PromptMode::Cards);
    EXPECT_TRUE(decodedPrompt.allowText);
    ASSERT_EQ(decodedPrompt.choices.size(), 1u);
    EXPECT_EQ(decodedPrompt.choices[0].id, "A");
    EXPECT_EQ(decodedPrompt.choices[0].label, "The Bungle Bungles");
    ASSERT_EQ(decodedPrompt.choices[0].attributes.size(), 5u);
    EXPECT_EQ(decodedPrompt.choices[0].attributes[0].first, "Number");
    EXPECT_EQ(decodedPrompt.choices[0].attributes[4].second, "Indigenous Culture");
    EXPECT_FALSE(decodePrompt(
        R"({"kind":"prompt","id":"p1","title":"t","mode":"other","choices":[],"allowText":true})",
        decodedPrompt));

    const Answer answer{"p1", "A"};
    EXPECT_EQ(encodeAnswer(answer), R"({"id":"p1","value":"A"})");
    Answer decodedAnswer;
    ASSERT_TRUE(decodeAnswer(encodeAnswer(answer), decodedAnswer));
    EXPECT_EQ(decodedAnswer.id, "p1");
    EXPECT_EQ(decodedAnswer.value, "A");
    EXPECT_FALSE(decodeAnswer(R"({"id":"p1"})", decodedAnswer));

    const Finish finish{"Game finished."};
    EXPECT_EQ(encodeFinish(finish), R"({"kind":"finish","text":"Game finished."})");
    Finish decodedFinish;
    ASSERT_TRUE(decodeFinish(encodeFinish(finish), decodedFinish));
    EXPECT_EQ(decodedFinish.text, finish.text);
}

TEST(Protocol, AnswerValidation) {
    Prompt prompt;
    prompt.id = "p1";
    prompt.mode = PromptMode::Cards;
    prompt.allowText = false;
    prompt.choices = {{"A", "A card", {}}, {"B", "Another card", {}}};

    EXPECT_TRUE(isValidAnswer(prompt, "A"));
    EXPECT_TRUE(isValidAnswer(prompt, "B"));
    EXPECT_FALSE(isValidAnswer(prompt, "Z"));
    EXPECT_FALSE(isValidAnswer(prompt, ""));
    EXPECT_TRUE(matchesAnswer(prompt, Answer{"p1", "A"}));
    EXPECT_FALSE(matchesAnswer(prompt, Answer{"p2", "A"}));

    prompt.allowText = true;
    EXPECT_TRUE(isValidAnswer(prompt, "typed answer"));
    EXPECT_FALSE(isValidAnswer(prompt, ""));

    prompt.mode = PromptMode::Text;
    prompt.choices.clear();
    EXPECT_TRUE(isValidAnswer(prompt, "free text"));
}

TEST(Protocol, HelloDetectionAndLegacyFallback) {
    int descriptors[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, descriptors), 0);
    Socket serverSide(descriptors[0]);
    Socket clientSide(descriptors[1]);

    const std::string helloFrame = encodeFrame('H', encodeHello({1, true, "desktop"}));
    ASSERT_EQ(send(clientSide.fd(), helloFrame.data(), helloFrame.size(), 0),
              static_cast<ssize_t>(helloFrame.size()));
    Hello hello;
    EXPECT_TRUE(detectHello(serverSide.fd(), hello, std::chrono::milliseconds(200)));
    EXPECT_EQ(hello.ui, "desktop");
    EXPECT_TRUE(hello.structured);

    // The handshake consumed exactly the H frame; the next frame is intact.
    const std::string expected = encodeAnswer({"p1", "A"});
    const std::string answerFrame = encodeFrame('A', expected);
    ASSERT_EQ(send(clientSide.fd(), answerFrame.data(), answerFrame.size(), 0),
              static_cast<ssize_t>(answerFrame.size()));
    char type = 0;
    std::string payload;
    ASSERT_TRUE(serverSide.receiveFrame(type, payload));
    EXPECT_EQ(type, 'A');
    EXPECT_EQ(payload, expected);

    // Silence falls back to legacy without eating any bytes.
    int legacy[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, legacy), 0);
    Socket legacyServer(legacy[0]);
    Socket legacyClient(legacy[1]);
    EXPECT_FALSE(detectHello(legacyServer.fd(), hello, std::chrono::milliseconds(10)));
    const std::string messageFrame = encodeFrame('M', "legacy message");
    ASSERT_EQ(send(legacyClient.fd(), messageFrame.data(), messageFrame.size(), 0),
              static_cast<ssize_t>(messageFrame.size()));
    ASSERT_TRUE(legacyServer.receiveFrame(type, payload));
    EXPECT_EQ(type, 'M');
    EXPECT_EQ(payload, "legacy message");
}

TEST(Prompt, EngineProducesStructuredPrompts) {
    std::mt19937 rng(777);
    std::ostringstream log;
    std::vector<Prompt> prompts;
    std::vector<Exchange> humans(1);
    humans[0] = [&](const Prompt& prompt, std::string* answer) {
        prompts.push_back(prompt);
        if (answer) {
            *answer = prompt.mode == PromptMode::Buttons ? "0" : prompt.choices.front().id;
        }
        return true;
    };
    play(1, humans, log, rng);

    bool sawCards = false;
    bool sawButtons = false;
    for (const Prompt& prompt : prompts) {
        if (prompt.mode == PromptMode::Cards) {
            sawCards = true;
            EXPECT_TRUE(prompt.title == "Choose a card to draft." ||
                        prompt.title == "Choose your hidden Throw card.");
            EXPECT_GE(prompt.choices.size(), 1u);
            EXPECT_LE(prompt.choices.size(), 7u); // the hand shrinks as cards are drafted
            EXPECT_TRUE(prompt.allowText);
            for (const Choice& choice : prompt.choices) {
                EXPECT_EQ(choice.id.size(), 1u);
                ASSERT_EQ(choice.attributes.size(), 5u);
                EXPECT_EQ(choice.attributes[0].first, "Number");
                EXPECT_EQ(choice.attributes[1].first, "Region");
                EXPECT_EQ(choice.attributes[2].first, "Collection");
                EXPECT_EQ(choice.attributes[3].first, "Animal");
                EXPECT_EQ(choice.attributes[4].first, "Activity");
            }
        } else if (prompt.mode == PromptMode::Buttons) {
            sawButtons = true;
            EXPECT_EQ(prompt.title,
                      "Choose one activity to score. Each activity can be scored once per game.");
            ASSERT_FALSE(prompt.choices.empty());
            EXPECT_EQ(prompt.choices.front().id, "0");
            EXPECT_EQ(prompt.choices.front().label, "Skip");
            for (const Choice& choice : prompt.choices) {
                EXPECT_TRUE(isValidAnswer(prompt, choice.id));
            }
        }
    }
    EXPECT_TRUE(sawCards);
    EXPECT_TRUE(sawButtons);
}

TEST(Prompt, LegacyRenderingParity) {
    Prompt cards;
    cards.title = "Choose a card to draft.";
    cards.mode = PromptMode::Cards;
    cards.allowText = true;
    cards.choices = {
        {"A",
         "The Bungle Bungles",
         {{"Number", "1"},
          {"Region", "Western Australia"},
          {"Collection", "Leaves"},
          {"Animal", "-"},
          {"Activity", "Indigenous Culture"}}},
        {"B",
         "The Pinnacles",
         {{"Number", "1"},
          {"Region", "Western Australia"},
          {"Collection", "-"},
          {"Animal", "Kangaroos"},
          {"Activity", "Sightseeing"}}},
    };
    EXPECT_EQ(renderPrompt(cards),
              "\nChoose a card to draft.\n"
              "  [A] The Bungle Bungles (1), Western Australia | Leaves | - | Indigenous Culture\n"
              "  [B] The Pinnacles (1), Western Australia | - | Kangaroos | Sightseeing\n"
              "Type a card letter or symbol: ");
    EXPECT_EQ(parsePrompt(renderPrompt(cards)).kind, PromptKind::Cards);

    Prompt buttons;
    buttons.title = "Choose one activity to score. Each activity can be scored once per game.";
    buttons.mode = PromptMode::Buttons;
    buttons.allowText = true;
    buttons.choices = {{"0", "Skip", {}}, {"1", "Bushwalking, 3 points", {}}};
    EXPECT_EQ(renderPrompt(buttons),
              "\nChoose one activity to score. Each activity can be scored once per game.\n"
              "  0) Skip\n"
              "  1) Bushwalking, 3 points\n"
              "Type a number: ");
    EXPECT_EQ(parsePrompt(renderPrompt(buttons)).kind, PromptKind::Numbers);
}

TEST(Prompt, EnginePromptsRenderLegacyText) {
    std::mt19937 rng(4242);
    std::ostringstream log;
    std::vector<Prompt> prompts;
    std::vector<Exchange> humans(1);
    humans[0] = [&](const Prompt& prompt, std::string* answer) {
        prompts.push_back(prompt);
        if (answer) {
            *answer = prompt.mode == PromptMode::Buttons ? "0" : prompt.choices.front().id;
        }
        return true;
    };
    play(1, humans, log, rng);
    bool checkedCards = false;
    bool checkedButtons = false;
    bool checkedThrow = false;
    for (const Prompt& prompt : prompts) {
        const std::string rendered = renderPrompt(prompt);
        // Rebuild the original text directly from deck.hpp for byte parity.
        std::ostringstream expected;
        expected << '\n' << prompt.title << '\n';
        if (prompt.mode == PromptMode::Cards) {
            checkedCards = true;
            checkedThrow = checkedThrow || prompt.title == "Choose your hidden Throw card.";
            for (const Choice& choice : prompt.choices) {
                ASSERT_EQ(choice.id.size(), 1u);
                const auto card = std::find_if(deck.begin(), deck.end(), [&](const Card& value) {
                    return value.site == choice.id.front();
                });
                ASSERT_NE(card, deck.end());
                expected << "  [" << card->site << "] " << card->name << " (" << card->number
                         << "), " << regions[card->region] << " | " << collections[card->collection]
                         << " | " << animals[card->animal] << " | " << activities[card->activity]
                         << '\n';
            }
            expected << "Type a card letter or symbol: ";
        } else if (prompt.mode == PromptMode::Buttons) {
            checkedButtons = true;
            for (const Choice& choice : prompt.choices) {
                expected << "  " << choice.id << ") " << choice.label << '\n';
            }
            expected << "Type a number: ";
        }
        EXPECT_EQ(rendered, expected.str());
    }
    EXPECT_TRUE(checkedCards);
    EXPECT_TRUE(checkedButtons);
    EXPECT_TRUE(checkedThrow);
}
