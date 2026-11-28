#include "terminal_ui.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

std::string TerminalUi::readAnswer() {
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        throw std::runtime_error("Console input closed.");
    }
    return answer;
}

void TerminalUi::show(const std::string& message) {
    show(boomerang::Message{message});
}

void TerminalUi::show(const boomerang::Message& message) {
    std::cout << message.text << std::flush;
}

std::string TerminalUi::ask(const std::string& prompt) {
    std::cout << prompt << std::flush;
    return readAnswer();
}

std::string TerminalUi::ask(const boomerang::Prompt& prompt) {
    std::cout << boomerang::renderPrompt(prompt) << std::flush;
    return readAnswer();
}

void TerminalUi::finished() {}

void TerminalUi::finished(const boomerang::Finish&) {}
