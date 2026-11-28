#include "protocol.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cerrno>
#include <initializer_list>
#include <sstream>
#include <system_error>
#include <utility>

namespace boomerang {
namespace {

constexpr std::size_t maxHeaderBytes = 8; // type + up to 5 digits + '\n' + slack

void writeEscaped(std::string& out, std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    out.push_back('"');
    for (const unsigned char character : text) {
        switch (character) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (character < 0x20) {
                out += "\\u00";
                out.push_back(hex[character >> 4]);
                out.push_back(hex[character & 0x0f]);
            } else {
                out.push_back(static_cast<char>(character));
            }
        }
    }
    out.push_back('"');
}

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    bool parse(JsonValue& out) {
        skipSpace();
        if (!parseValue(out, 0)) {
            return false;
        }
        skipSpace();
        return position_ == text_.size();
    }

private:
    static bool isSpace(char character) {
        return character == ' ' || character == '\t' || character == '\n' || character == '\r';
    }

    void skipSpace() {
        while (position_ < text_.size() && isSpace(text_[position_])) {
            ++position_;
        }
    }

    bool parseValue(JsonValue& out, int depth) {
        if (depth > 32) {
            return false;
        }
        skipSpace();
        if (position_ >= text_.size()) {
            return false;
        }
        switch (text_[position_]) {
        case '{': return parseObject(out, depth);
        case '[': return parseArray(out, depth);
        case '"':
            out.type = JsonValue::Type::String;
            return parseString(out.text);
        case 't': return parseLiteral("true", out, JsonValue::Type::Bool, true);
        case 'f': return parseLiteral("false", out, JsonValue::Type::Bool, false);
        case 'n': return parseLiteral("null", out, JsonValue::Type::Null, false);
        default: return parseNumber(out);
        }
    }

    bool parseLiteral(std::string_view literal, JsonValue& out, JsonValue::Type type, bool value) {
        if (text_.substr(position_, literal.size()) != literal) {
            return false;
        }
        position_ += literal.size();
        out.type = type;
        out.boolean = value;
        return true;
    }

    bool parseNumber(JsonValue& out) {
        const auto start = position_;
        if (text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
            return false;
        }
        while (position_ < text_.size() &&
               std::isdigit(static_cast<unsigned char>(text_[position_]))) {
            ++position_;
        }
        long long parsed = 0;
        const auto* const end = text_.data() + position_;
        const auto [converted, error] = std::from_chars(text_.data() + start, end, parsed);
        if (error != std::errc{} || converted != end) {
            return false;
        }
        out.type = JsonValue::Type::Number;
        out.number = parsed;
        return true;
    }

    bool parseString(std::string& out) {
        if (position_ >= text_.size() || text_[position_] != '"') {
            return false;
        }
        ++position_;
        while (position_ < text_.size()) {
            const auto character = static_cast<unsigned char>(text_[position_++]);
            if (character == '"') {
                return true;
            }
            if (character == '\\') {
                if (position_ >= text_.size()) {
                    return false;
                }
                switch (text_[position_++]) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (!parseUnicode(out)) {
                        return false;
                    }
                    break;
                default: return false;
                }
                continue;
            }
            if (character < 0x20) {
                return false;
            }
            out.push_back(static_cast<char>(character));
        }
        return false;
    }

    bool hex4(unsigned& value) {
        if (position_ + 4 > text_.size()) {
            return false;
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char character = text_[position_++];
            unsigned digit = 0;
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = static_cast<unsigned>(character - 'a') + 10;
            } else if (character >= 'A' && character <= 'F') {
                digit = static_cast<unsigned>(character - 'A') + 10;
            } else {
                return false;
            }
            value = value * 16 + digit;
        }
        return true;
    }

    static void appendUtf8(std::string& out, unsigned code) {
        if (code <= 0x7f) {
            out.push_back(static_cast<char>(code));
        } else if (code <= 0x7ff) {
            out.push_back(static_cast<char>(0xc0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else if (code <= 0xffff) {
            out.push_back(static_cast<char>(0xe0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else {
            out.push_back(static_cast<char>(0xf0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        }
    }

    bool parseUnicode(std::string& out) {
        unsigned code = 0;
        if (!hex4(code)) {
            return false;
        }
        if (code >= 0xd800 && code <= 0xdbff) {
            if (position_ + 6 > text_.size() || text_[position_] != '\\' ||
                text_[position_ + 1] != 'u') {
                return false;
            }
            position_ += 2;
            unsigned low = 0;
            if (!hex4(low) || low < 0xdc00 || low > 0xdfff) {
                return false;
            }
            code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
        } else if (code >= 0xdc00 && code <= 0xdfff) {
            return false;
        }
        appendUtf8(out, code);
        return true;
    }

    bool parseObject(JsonValue& out, int depth) {
        ++position_; // '{'
        out.type = JsonValue::Type::Object;
        skipSpace();
        if (position_ < text_.size() && text_[position_] == '}') {
            ++position_;
            return true;
        }
        while (true) {
            skipSpace();
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipSpace();
            if (position_ >= text_.size() || text_[position_] != ':') {
                return false;
            }
            ++position_;
            JsonValue value;
            if (!parseValue(value, depth + 1)) {
                return false;
            }
            out.members.emplace_back(std::move(key), std::move(value));
            skipSpace();
            if (position_ >= text_.size()) {
                return false;
            }
            if (text_[position_] == '}') {
                ++position_;
                return true;
            }
            if (text_[position_] != ',') {
                return false;
            }
            ++position_;
        }
    }

    bool parseArray(JsonValue& out, int depth) {
        ++position_; // '['
        out.type = JsonValue::Type::Array;
        skipSpace();
        if (position_ < text_.size() && text_[position_] == ']') {
            ++position_;
            return true;
        }
        while (true) {
            JsonValue item;
            if (!parseValue(item, depth + 1)) {
                return false;
            }
            out.items.push_back(std::move(item));
            skipSpace();
            if (position_ >= text_.size()) {
                return false;
            }
            if (text_[position_] == ']') {
                ++position_;
                return true;
            }
            if (text_[position_] != ',') {
                return false;
            }
            ++position_;
        }
    }

    std::string_view text_;
    std::size_t position_{};
};

const JsonValue* member(const JsonValue& object, std::string_view key, JsonValue::Type type) {
    const JsonValue* found = jsonMember(object, key);
    return found && found->type == type ? found : nullptr;
}

bool stringMember(const JsonValue& object, std::string_view key, std::string& out) {
    const JsonValue* found = member(object, key, JsonValue::Type::String);
    if (!found) {
        return false;
    }
    out = found->text;
    return true;
}

bool onlyKeys(const JsonValue& object, std::initializer_list<std::string_view> allowed) {
    if (object.type != JsonValue::Type::Object) {
        return false;
    }
    for (const auto& [key, value] : object.members) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), std::string_view(key)) == allowed.end()) {
            return false;
        }
    }
    return true;
}

JsonValue choiceJson(const Choice& choice) {
    JsonValue result = jsonObject();
    jsonSet(result, "id", jsonString(choice.id));
    jsonSet(result, "label", jsonString(choice.label));
    JsonValue attributes = jsonObject();
    for (const auto& [key, value] : choice.attributes) {
        jsonSet(attributes, key, jsonString(value));
    }
    jsonSet(result, "attributes", std::move(attributes));
    return result;
}

bool choiceFromJson(const JsonValue& value, Choice& out) {
    if (!onlyKeys(value, {"id", "label", "attributes"})) {
        return false;
    }
    Choice choice;
    if (!stringMember(value, "id", choice.id) || choice.id.empty() ||
        !stringMember(value, "label", choice.label)) {
        return false;
    }
    const JsonValue* attributes = member(value, "attributes", JsonValue::Type::Object);
    if (!attributes) {
        return false;
    }
    for (const auto& [key, attribute] : attributes->members) {
        if (attribute.type != JsonValue::Type::String) {
            return false;
        }
        choice.attributes.emplace_back(key, attribute.text);
    }
    out = std::move(choice);
    return true;
}

std::string_view attribute(const Choice& choice, std::string_view key) {
    for (const auto& [name, value] : choice.attributes) {
        if (name == key) {
            return value;
        }
    }
    return {};
}

// Reads at most one frame from fd, consuming exactly its bytes so the normal
// Socket reader stays aligned. Never over-reads into a following frame.
bool readFrame(int fd, std::chrono::steady_clock::time_point deadline, Frame& frame) {
    const auto waitForData = [fd, deadline]() {
        for (;;) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return false;
            }
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       deadline - now)
                                       .count();
            pollfd descriptor{fd, POLLIN, 0};
            const int ready = poll(&descriptor, 1, static_cast<int>(std::max<long long>(0, remaining)));
            if (ready < 0 && errno == EINTR) {
                continue;
            }
            return ready > 0 && (descriptor.revents & POLLIN) != 0;
        }
    };
    const auto readSome = [fd, &waitForData](char* destination, std::size_t count) -> ssize_t {
        if (!waitForData()) {
            return -1;
        }
        ssize_t received;
        do {
            received = recv(fd, destination, count, 0);
        } while (received < 0 && errno == EINTR);
        return received;
    };

    std::string header;
    while (header.size() < maxHeaderBytes) {
        char byte = 0;
        if (readSome(&byte, 1) <= 0) {
            return false;
        }
        if (byte == '\n') {
            break;
        }
        header.push_back(byte);
    }
    if (header.size() >= maxHeaderBytes) {
        return false;
    }
    std::size_t length = 0;
    if (!decodeFrameHeader(header, frame.type, length)) {
        return false;
    }
    frame.payload.resize(length);
    std::size_t receivedLength = 0;
    while (receivedLength < length) {
        const ssize_t received =
            readSome(frame.payload.data() + receivedLength, length - receivedLength);
        if (received <= 0) {
            return false;
        }
        receivedLength += static_cast<std::size_t>(received);
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------

std::string encodeFrame(char type, std::string_view payload) {
    if (payload.size() > static_cast<std::size_t>(maxFrame)) {
        return {};
    }
    std::string result;
    result.reserve(payload.size() + maxHeaderBytes);
    result.push_back(type);
    result += std::to_string(payload.size());
    result.push_back('\n');
    result.append(payload);
    return result;
}

bool decodeFrameHeader(std::string_view header, char& type, std::size_t& length) {
    if (header.size() < 2 || header.size() > maxHeaderBytes) {
        return false;
    }
    const auto first = static_cast<unsigned char>(header.front());
    if (!std::isalpha(first)) {
        return false;
    }
    unsigned long long value = 0;
    for (const char digit : header.substr(1)) {
        if (digit < '0' || digit > '9') {
            return false;
        }
        value = value * 10 + static_cast<unsigned>(digit - '0');
        if (value > static_cast<unsigned long long>(maxFrame)) {
            return false;
        }
    }
    type = static_cast<char>(first);
    length = static_cast<std::size_t>(value);
    return true;
}

FrameStatus decodeFrame(std::string_view bytes, Frame& frame, std::size_t& consumed) {
    consumed = 0;
    const auto newline = bytes.find('\n');
    if (newline == std::string_view::npos) {
        return bytes.size() > maxHeaderBytes ? FrameStatus::Invalid : FrameStatus::Incomplete;
    }
    if (newline + 1 > maxHeaderBytes) {
        return FrameStatus::Invalid;
    }
    char type = 0;
    std::size_t length = 0;
    if (!decodeFrameHeader(bytes.substr(0, newline), type, length)) {
        return FrameStatus::Invalid;
    }
    const std::size_t headerSize = newline + 1;
    if (bytes.size() < headerSize + length) {
        return FrameStatus::Incomplete;
    }
    frame.type = type;
    frame.payload.assign(bytes.substr(headerSize, length));
    consumed = headerSize + length;
    return FrameStatus::Ok;
}

// ---------------------------------------------------------------------------
// Tiny JSON
// ---------------------------------------------------------------------------

JsonValue jsonNull() { return {}; }

JsonValue jsonBool(bool value) {
    JsonValue result;
    result.type = JsonValue::Type::Bool;
    result.boolean = value;
    return result;
}

JsonValue jsonNumber(long long value) {
    JsonValue result;
    result.type = JsonValue::Type::Number;
    result.number = value;
    return result;
}

JsonValue jsonString(std::string value) {
    JsonValue result;
    result.type = JsonValue::Type::String;
    result.text = std::move(value);
    return result;
}

JsonValue jsonArray() {
    JsonValue result;
    result.type = JsonValue::Type::Array;
    return result;
}

JsonValue jsonObject() {
    JsonValue result;
    result.type = JsonValue::Type::Object;
    return result;
}

void jsonAppend(JsonValue& array, JsonValue value) {
    array.items.push_back(std::move(value));
}

void jsonSet(JsonValue& object, std::string key, JsonValue value) {
    object.members.emplace_back(std::move(key), std::move(value));
}

const JsonValue* jsonMember(const JsonValue& object, std::string_view key) {
    if (object.type != JsonValue::Type::Object) {
        return nullptr;
    }
    for (const auto& [name, value] : object.members) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

std::string toJson(const JsonValue& value) {
    switch (value.type) {
    case JsonValue::Type::Null:
        return "null";
    case JsonValue::Type::Bool:
        return value.boolean ? "true" : "false";
    case JsonValue::Type::Number:
        return std::to_string(value.number);
    case JsonValue::Type::String: {
        std::string result;
        writeEscaped(result, value.text);
        return result;
    }
    case JsonValue::Type::Array: {
        std::string result = "[";
        for (std::size_t i = 0; i < value.items.size(); ++i) {
            if (i != 0) {
                result += ',';
            }
            result += toJson(value.items[i]);
        }
        result += ']';
        return result;
    }
    case JsonValue::Type::Object: {
        std::string result = "{";
        for (std::size_t i = 0; i < value.members.size(); ++i) {
            if (i != 0) {
                result += ',';
            }
            writeEscaped(result, value.members[i].first);
            result += ':';
            result += toJson(value.members[i].second);
        }
        result += '}';
        return result;
    }
    }
    return "null";
}

bool parseJson(std::string_view text, JsonValue& value) {
    JsonParser parser(text);
    return parser.parse(value);
}

// ---------------------------------------------------------------------------
// Structured objects
// ---------------------------------------------------------------------------

std::string_view promptModeName(PromptMode mode) {
    switch (mode) {
    case PromptMode::Cards: return "cards";
    case PromptMode::Buttons: return "buttons";
    case PromptMode::Text: return "text";
    }
    return "text";
}

bool parsePromptMode(std::string_view name, PromptMode& mode) {
    if (name == "cards") {
        mode = PromptMode::Cards;
    } else if (name == "buttons") {
        mode = PromptMode::Buttons;
    } else if (name == "text") {
        mode = PromptMode::Text;
    } else {
        return false;
    }
    return true;
}

std::string encodeHello(const Hello& hello) {
    JsonValue result = jsonObject();
    jsonSet(result, "v", jsonNumber(hello.v));
    jsonSet(result, "structured", jsonBool(hello.structured));
    jsonSet(result, "ui", jsonString(hello.ui));
    return toJson(result);
}

bool decodeHello(std::string_view json, Hello& out) {
    JsonValue value;
    if (!parseJson(json, value) || !onlyKeys(value, {"v", "structured", "ui"})) {
        return false;
    }
    const JsonValue* version = member(value, "v", JsonValue::Type::Number);
    const JsonValue* structured = member(value, "structured", JsonValue::Type::Bool);
    if (!version || version->number != 1 || !structured || !structured->boolean) {
        return false;
    }
    Hello hello;
    hello.v = static_cast<int>(version->number);
    hello.structured = structured->boolean;
    if (!stringMember(value, "ui", hello.ui)) {
        return false;
    }
    out = hello;
    return true;
}

std::string encodeMessage(const Message& message) {
    JsonValue result = jsonObject();
    jsonSet(result, "kind", jsonString("message"));
    jsonSet(result, "text", jsonString(message.text));
    return toJson(result);
}

bool decodeMessage(std::string_view json, Message& out) {
    JsonValue value;
    if (!parseJson(json, value) || !onlyKeys(value, {"kind", "text"})) {
        return false;
    }
    std::string kind;
    if (!stringMember(value, "kind", kind) || kind != "message") {
        return false;
    }
    Message message;
    if (!stringMember(value, "text", message.text)) {
        return false;
    }
    out = std::move(message);
    return true;
}

std::string encodeChoice(const Choice& choice) {
    return toJson(choiceJson(choice));
}

bool decodeChoice(std::string_view json, Choice& out) {
    JsonValue value;
    return parseJson(json, value) && choiceFromJson(value, out);
}

std::string encodePrompt(const Prompt& prompt) {
    JsonValue result = jsonObject();
    jsonSet(result, "kind", jsonString("prompt"));
    jsonSet(result, "id", jsonString(prompt.id));
    jsonSet(result, "title", jsonString(prompt.title));
    jsonSet(result, "mode", jsonString(std::string(promptModeName(prompt.mode))));
    JsonValue choices = jsonArray();
    for (const auto& choice : prompt.choices) {
        jsonAppend(choices, choiceJson(choice));
    }
    jsonSet(result, "choices", std::move(choices));
    jsonSet(result, "allowText", jsonBool(prompt.allowText));
    return toJson(result);
}

bool decodePrompt(std::string_view json, Prompt& out) {
    JsonValue value;
    if (!parseJson(json, value) ||
        !onlyKeys(value, {"kind", "id", "title", "mode", "choices", "allowText"})) {
        return false;
    }
    std::string kind;
    std::string modeName;
    if (!stringMember(value, "kind", kind) || kind != "prompt") {
        return false;
    }
    Prompt prompt;
    if (!stringMember(value, "id", prompt.id) || prompt.id.empty() ||
        !stringMember(value, "title", prompt.title) ||
        !stringMember(value, "mode", modeName) || !parsePromptMode(modeName, prompt.mode)) {
        return false;
    }
    const JsonValue* choices = member(value, "choices", JsonValue::Type::Array);
    const JsonValue* allowText = member(value, "allowText", JsonValue::Type::Bool);
    if (!choices || !allowText) {
        return false;
    }
    for (const JsonValue& choice : choices->items) {
        Choice parsed;
        if (!choiceFromJson(choice, parsed)) {
            return false;
        }
        prompt.choices.push_back(std::move(parsed));
    }
    prompt.allowText = allowText->boolean;
    out = std::move(prompt);
    return true;
}

std::string encodeAnswer(const Answer& answer) {
    JsonValue result = jsonObject();
    jsonSet(result, "id", jsonString(answer.id));
    jsonSet(result, "value", jsonString(answer.value));
    return toJson(result);
}

bool decodeAnswer(std::string_view json, Answer& out) {
    JsonValue value;
    if (!parseJson(json, value) || !onlyKeys(value, {"id", "value"})) {
        return false;
    }
    Answer answer;
    if (!stringMember(value, "id", answer.id) || !stringMember(value, "value", answer.value)) {
        return false;
    }
    out = std::move(answer);
    return true;
}

std::string encodeFinish(const Finish& finish) {
    JsonValue result = jsonObject();
    jsonSet(result, "kind", jsonString("finish"));
    jsonSet(result, "text", jsonString(finish.text));
    return toJson(result);
}

bool decodeFinish(std::string_view json, Finish& out) {
    JsonValue value;
    if (!parseJson(json, value) || !onlyKeys(value, {"kind", "text"})) {
        return false;
    }
    std::string kind;
    if (!stringMember(value, "kind", kind) || kind != "finish") {
        return false;
    }
    Finish finish;
    if (!stringMember(value, "text", finish.text)) {
        return false;
    }
    out = std::move(finish);
    return true;
}

std::string renderPrompt(const Prompt& prompt) {
    std::ostringstream out;
    out << '\n' << prompt.title << '\n';
    if (prompt.mode == PromptMode::Cards) {
        for (const Choice& choice : prompt.choices) {
            out << "  [" << choice.id << "] " << choice.label << " ("
                << attribute(choice, "Number") << "), " << attribute(choice, "Region")
                << " | " << attribute(choice, "Collection") << " | "
                << attribute(choice, "Animal") << " | " << attribute(choice, "Activity")
                << '\n';
        }
        out << "Type a card letter or symbol: ";
    } else if (prompt.mode == PromptMode::Buttons) {
        for (const Choice& choice : prompt.choices) {
            out << "  " << choice.id << ") " << choice.label << '\n';
        }
        out << "Type a number: ";
    }
    return out.str();
}

bool isValidAnswer(const Prompt& prompt, std::string_view value) {
    if (value.empty()) {
        return false;
    }
    for (const Choice& choice : prompt.choices) {
        if (choice.id == value) {
            return true;
        }
    }
    return prompt.allowText;
}

bool matchesAnswer(const Prompt& prompt, const Answer& answer) {
    return answer.id == prompt.id && isValidAnswer(prompt, answer.value);
}

bool detectHello(int fd, Hello& hello, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    Frame frame;
    if (!readFrame(fd, deadline, frame) || frame.type != 'H') {
        return false;
    }
    Hello parsed;
    if (!decodeHello(frame.payload, parsed) || parsed.v != 1 || !parsed.structured) {
        return false;
    }
    hello = parsed;
    return true;
}

} // namespace boomerang
