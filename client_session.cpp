#include "client_session.hpp"

#include "client_ui.hpp"

#include <stdexcept>
#include <string>

int runClientSession(Socket& server, ClientUi& ui) {
    const bool structured = ui.structured();
    if (structured && !server.sendFrame('H', boomerang::encodeHello({1, true, "terminal"}))) {
        throw std::runtime_error("Could not send the hello frame.");
    }

    char type = 0;
    std::string payload;
    while (server.receiveFrame(type, payload)) {
        if (structured) {
            if (type == 'F') {
                boomerang::Finish finish;
                if (!boomerang::decodeFinish(payload, finish)) {
                    throw std::runtime_error("Invalid finish frame.");
                }
                ui.finished(finish);
                return 0;
            }
            if (type == 'M') {
                boomerang::Message message;
                if (!boomerang::decodeMessage(payload, message)) {
                    throw std::runtime_error("Invalid message frame.");
                }
                ui.show(message);
                continue;
            }
            if (type == 'P') {
                boomerang::Prompt prompt;
                if (!boomerang::decodePrompt(payload, prompt)) {
                    throw std::runtime_error("Invalid prompt frame.");
                }
                const std::string answer = ui.ask(prompt);
                if (!server.sendFrame('A', boomerang::encodeAnswer({prompt.id, answer}))) {
                    break;
                }
                continue;
            }
            throw std::runtime_error("Unexpected server message.");
        }

        // Legacy mode: exactly the original text protocol.
        if (type == 'F' && payload.empty()) {
            ui.finished();
            return 0;
        }
        if (type != 'Q' && type != 'M') {
            throw std::runtime_error("Unexpected server message.");
        }
        if (type == 'M') {
            ui.show(payload);
        } else {
            const std::string answer = ui.ask(payload);
            if (!server.sendFrame('A', answer)) {
                break;
            }
        }
    }
    throw std::runtime_error("Connection closed before the game ended.");
}
