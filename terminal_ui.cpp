#include "terminal_ui.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

void TerminalUi::show(const std::string& message) {
    std::cout << message << std::flush;
}

std::string TerminalUi::ask(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        throw std::runtime_error("Console input closed.");
    }
    return answer;
}

void TerminalUi::finished() {}
