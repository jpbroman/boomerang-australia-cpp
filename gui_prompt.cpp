#include "gui_prompt.hpp"

#include "game.hpp"

#include <sstream>
#include <string>

ParsedPrompt parsePrompt(const std::string& prompt) {
    ParsedPrompt result;

    if (prompt.find("Type a card letter or symbol:") != std::string::npos) {
        result.kind = PromptKind::Cards;
        std::istringstream stream(prompt);
        std::string line;
        while (std::getline(stream, line)) {
            if (line.size() < 5 || line[0] != ' ' || line[1] != ' ' || line[2] != '[') {
                continue;
            }
            const auto close = line.find(']');
            if (close == std::string::npos) {
                continue;
            }
            const auto name_start = close + 2;
            const auto name_end = line.find(" (", name_start);
            CardOption option;
            option.site = line[3];
            option.name = name_end == std::string::npos
                ? line.substr(name_start)
                : line.substr(name_start, name_end - name_start);
            option.detail = line.substr(name_start);
            result.cards.push_back(option);
        }
        return result;
    }

    if (prompt.find("Type a number:") != std::string::npos) {
        result.kind = PromptKind::Numbers;
        std::istringstream stream(prompt);
        std::string line;
        while (std::getline(stream, line)) {
            if (line.size() < 4 || line[0] != ' ' || line[1] != ' ') {
                continue;
            }
            const auto close = line.find(')');
            if (close == std::string::npos || close <= 2) {
                continue;
            }
            const auto value = line.substr(2, close - 2);
            bool digits = true;
            for (const char character : value) {
                if (character < '0' || character > '9') {
                    digits = false;
                    break;
                }
            }
            if (!digits) {
                continue;
            }
            result.buttons.push_back({value, boomerang::trim(line.substr(close + 1))});
        }
        return result;
    }

    return result;
}
