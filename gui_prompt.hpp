#pragma once

#include <string>
#include <vector>

struct CardOption {
    char site;
    std::string name;
    std::string detail;
};

struct ButtonOption {
    std::string value;
    std::string label;
};

enum class PromptKind { Cards, Numbers, Unknown };

struct ParsedPrompt {
    PromptKind kind{PromptKind::Unknown};
    std::vector<CardOption> cards;
    std::vector<ButtonOption> buttons;
};

// Turns a text protocol prompt into options a GUI can render as buttons.
ParsedPrompt parsePrompt(const std::string& prompt);
