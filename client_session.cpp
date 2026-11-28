#include "client_session.hpp"

#include "client_ui.hpp"

#include <stdexcept>
#include <string>

int runClientSession(Socket& server, ClientUi& ui) {
    char type;
    std::string message;

    while (server.receiveFrame(type, message)) {
        if (type == 'F' && message.empty()) {
            ui.finished();
            return 0;
        }
        if (type != 'Q' && type != 'M') {
            throw std::runtime_error("Unexpected server message.");
        }

        if (type == 'M') {
            ui.show(message);
        } else {
            const std::string answer = ui.ask(message);
            if (!server.sendFrame('A', answer)) {
                break;
            }
        }
    }
    throw std::runtime_error("Connection closed before the game ended.");
}
