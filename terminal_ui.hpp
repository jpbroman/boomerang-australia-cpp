#pragma once

#include "client_ui.hpp"

class TerminalUi final : public ClientUi {
public:
    void show(const std::string& message) override;
    std::string ask(const std::string& prompt) override;
    void finished() override;
};
