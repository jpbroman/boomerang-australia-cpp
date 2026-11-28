#pragma once

#include <string>

// Presentation seam for the network client. A graphical UI implements this
// interface; the protocol loop only depends on it.
class ClientUi {
public:
    virtual ~ClientUi() = default;

    // Plain message frame ('M').
    virtual void show(const std::string& message) = 0;

    // Question frame ('Q'): display the prompt and return the user's answer.
    virtual std::string ask(const std::string& prompt) = 0;

    // Game finished ('F').
    virtual void finished() = 0;
};
