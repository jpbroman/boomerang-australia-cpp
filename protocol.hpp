#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Transport constants shared by the client and the server.
inline constexpr int port = 2048;
inline constexpr int maxFrame = 65536;

namespace boomerang {

// ---------------------------------------------------------------------------
// Frames: "<type><utf8-byte-length>\n<payload-bytes>"
// ---------------------------------------------------------------------------

struct Frame {
    char type{};
    std::string payload;
};

enum class FrameStatus { Ok, Incomplete, Invalid };

// Returns an empty string when the payload exceeds maxFrame.
std::string encodeFrame(char type, std::string_view payload);

// Parses the ASCII header ("H26", "M7", ...). Length counts UTF-8 bytes.
bool decodeFrameHeader(std::string_view header, char& type, std::size_t& length);

// Parses one frame from `bytes`; `consumed` is the number of bytes used on Ok.
// Trailing bytes after the frame are allowed.
FrameStatus decodeFrame(std::string_view bytes, Frame& frame, std::size_t& consumed);

// ---------------------------------------------------------------------------
// Tiny JSON value/writer/parser - no external dependency.
// Objects keep member order so Choice.attributes stays ordered.
// ---------------------------------------------------------------------------

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type{Type::Null};
    bool boolean{};
    long long number{};
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;
};

JsonValue jsonNull();
JsonValue jsonBool(bool value);
JsonValue jsonNumber(long long value);
JsonValue jsonString(std::string value);
JsonValue jsonArray();
JsonValue jsonObject();
void jsonAppend(JsonValue& array, JsonValue value);
void jsonSet(JsonValue& object, std::string key, JsonValue value);
const JsonValue* jsonMember(const JsonValue& object, std::string_view key);

std::string toJson(const JsonValue& value);
bool parseJson(std::string_view text, JsonValue& value);

// ---------------------------------------------------------------------------
// Plain protocol objects (see code-gui/protocol/schema.json).
// ---------------------------------------------------------------------------

struct Hello {
    int v{1};
    bool structured{false};
    std::string ui;
};

struct Message {
    std::string text;
};

struct Answer {
    std::string id;
    std::string value;
};

struct Finish {
    std::string text;
};

enum class PromptMode { Cards, Buttons, Text };

std::string_view promptModeName(PromptMode mode);
bool parsePromptMode(std::string_view name, PromptMode& mode);

struct Choice {
    std::string id;
    std::string label;
    // Ordered string-to-string facts to display next to the choice.
    std::vector<std::pair<std::string, std::string>> attributes;
};

struct Prompt {
    // Assigned by the transport (p1, p2, ...) before a P frame is sent.
    std::string id;
    std::string title;
    PromptMode mode{PromptMode::Text};
    std::vector<Choice> choices;
    bool allowText{false};
};

std::string encodeHello(const Hello& hello);
bool decodeHello(std::string_view json, Hello& hello);

std::string encodeMessage(const Message& message);
bool decodeMessage(std::string_view json, Message& message);

std::string encodeChoice(const Choice& choice);
bool decodeChoice(std::string_view json, Choice& choice);

std::string encodePrompt(const Prompt& prompt);
bool decodePrompt(std::string_view json, Prompt& prompt);

std::string encodeAnswer(const Answer& answer);
bool decodeAnswer(std::string_view json, Answer& answer);

std::string encodeFinish(const Finish& finish);
bool decodeFinish(std::string_view json, Finish& finish);

// Renders the structured prompt back into the original legacy Q text,
// byte for byte (including "Type a card letter or symbol: " and
// "Type a number: ").
std::string renderPrompt(const Prompt& prompt);

// An answer is valid when it names a choice or is free text (allowText).
bool isValidAnswer(const Prompt& prompt, std::string_view value);
// Also checks that the client echoed the server-assigned prompt id.
bool matchesAnswer(const Prompt& prompt, const Answer& answer);

// Reads an optional first H frame from `fd` within `timeout`. Returns false
// for silence, a non-H frame or an unknown/unstructured hello; no bytes are
// consumed unless a complete frame was available.
bool detectHello(int fd, Hello& hello,
                 std::chrono::milliseconds timeout = std::chrono::milliseconds(100));

} // namespace boomerang
