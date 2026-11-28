#pragma once

#include "client_ui.hpp"

class TerminalUi final : public ClientUi {
public:
    explicit TerminalUi(bool structured = true) : structured_{structured} {}

    using ClientUi::ask;
    using ClientUi::finished;
    using ClientUi::show;

    bool structured() const override { return structured_; }

    // Legacy adapters.
    void show(const std::string& message) override;
    std::string ask(const std::string& prompt) override;
    void finished() override;

    // Structured v1 interface.
    void show(const boomerang::Message& message) override;
    std::string ask(const boomerang::Prompt& prompt) override;
    void finished(const boomerang::Finish& finish) override;

private:
    static std::string readAnswer();
    bool structured_;
};
