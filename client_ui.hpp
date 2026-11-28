#pragma once

#include "protocol.hpp"

#include <string>

// Presentation seam for the network client. Contains no socket code.
//
// The string-based methods are the original v0 interface used by the GTK
// client, which deliberately stays in legacy mode. Structured UIs opt in via
// structured() and override the object-based v1 methods; the defaults adapt
// v1 objects to the legacy interface.
class ClientUi {
public:
    virtual ~ClientUi() = default;

    // Plain text message frame ('M').
    virtual void show(const std::string& message) = 0;

    // Legacy question frame ('Q'): display the prompt and return the answer.
    virtual std::string ask(const std::string& prompt) = 0;

    // Game finished ('F').
    virtual void finished() = 0;

    // True when this UI understands the structured v1 frames.
    virtual bool structured() const { return false; }

    virtual void show(const boomerang::Message& message) { show(message.text); }
    virtual std::string ask(const boomerang::Prompt& prompt) {
        return ask(boomerang::renderPrompt(prompt));
    }
    virtual void finished(const boomerang::Finish& finish) {
        (void)finish;
        finished();
    }
};
