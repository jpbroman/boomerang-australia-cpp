#include "client_session.hpp"
#include "client_ui.hpp"
#include "game.hpp"
#include "gui_app.hpp"
#include "protocol.hpp"
#include "socket.hpp"
#include "terminal_ui.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace {

using boomerang::number;
using boomerang::trim;

[[noreturn]] void socketError(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

Socket listenForPlayers(int humans) {
    Socket server(socket(AF_INET, SOCK_STREAM, 0));
    if (server.fd() < 0) {
        socketError("socket");
    }
    const int reuse = 1;
    if (setsockopt(server.fd(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        socketError("setsockopt");
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(server.fd(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) < 0) {
        socketError("bind");
    }
    if (listen(server.fd(), humans) < 0) {
        socketError("listen");
    }
    return server;
}

std::string uiChoice() {
    const char* setting = std::getenv("BOOMERANG_UI");
    const std::string choice = setting ? setting : "terminal";
    return choice.empty() ? "terminal" : choice;
}

std::unique_ptr<ClientUi> makeClientUi(const std::string& choice, bool structured) {
    if (choice == "terminal") {
        return std::make_unique<TerminalUi>(structured);
    }
    throw std::runtime_error(
        "Unknown UI '" + choice + "'. Use 'terminal' or 'gui'.");
}

// One accepted connection and its negotiated protocol mode.
struct ClientBridge {
    std::shared_ptr<Socket> socket;
    bool structured{};
    int promptNumber{};

    std::string nextId() { return "p" + std::to_string(++promptNumber); }
};

bool sendMessage(const ClientBridge& bridge, const std::string& text) {
    if (bridge.structured) {
        return bridge.socket->sendFrame('M', boomerang::encodeMessage({text}));
    }
    return bridge.socket->sendFrame('M', text);
}

void sendError(const ClientBridge& bridge, const std::string& text) {
    bridge.socket->sendFrame('M', boomerang::encodeMessage({text}));
}

std::string answerError(const boomerang::Prompt& prompt) {
    switch (prompt.mode) {
    case boomerang::PromptMode::Cards: return "That card is not in your hand.";
    case boomerang::PromptMode::Buttons: return "That number is not one of the choices.";
    case boomerang::PromptMode::Text: return "Please enter an answer.";
    }
    return "Please enter an answer.";
}

// Mirrors the engine's validation so legacy clients see the original
// "That card ... " / "That number ... " prefix on a repeated Q frame.
bool isValidLegacyAnswer(const boomerang::Prompt& prompt, const std::string& received,
                         std::string& error) {
    const std::string answer = trim(received);
    if (prompt.mode == boomerang::PromptMode::Cards) {
        if (answer.size() == 1) {
            const int site = std::toupper(static_cast<unsigned char>(answer.front()));
            for (const auto& choice : prompt.choices) {
                if (!choice.id.empty() && choice.id.front() == site) {
                    return true;
                }
            }
        }
        error = "That card is not in your hand. ";
        return false;
    }
    if (prompt.mode == boomerang::PromptMode::Buttons) {
        const int value = number(answer);
        if (value >= 0 && value < static_cast<int>(prompt.choices.size())) {
            return true;
        }
        error = "That number is not one of the choices. ";
        return false;
    }
    if (!answer.empty()) {
        return true;
    }
    error = "Please enter an answer. ";
    return false;
}

bool exchangeWithClient(const std::shared_ptr<ClientBridge>& bridge,
                        const boomerang::Prompt& prompt, std::string* answer) {
    Socket& socket = *bridge->socket;
    // A null answer is a plain update (M), never a question.
    if (!answer) {
        return sendMessage(*bridge, prompt.title);
    }
    if (!bridge->structured) {
        std::string errorPrefix;
        for (;;) {
            if (!socket.sendFrame('Q', errorPrefix + boomerang::renderPrompt(prompt))) {
                return false;
            }
            char type = 0;
            std::string received;
            if (!socket.receiveFrame(type, received) || type != 'A') {
                return false;
            }
            if (isValidLegacyAnswer(prompt, received, errorPrefix)) {
                *answer = received;
                return true;
            }
        }
    }

    boomerang::Prompt asked = prompt;
    asked.id = bridge->nextId();
    const std::string frame = boomerang::encodePrompt(asked);
    for (;;) {
        if (!socket.sendFrame('P', frame)) {
            return false;
        }
        char type = 0;
        std::string payload;
        if (!socket.receiveFrame(type, payload)) {
            return false;
        }
        if (type != 'A') {
            sendError(*bridge, "Expected an answer frame.");
            continue;
        }
        boomerang::Answer received;
        if (!boomerang::decodeAnswer(payload, received)) {
            sendError(*bridge, "Invalid answer frame.");
            continue;
        }
        if (received.id != asked.id) {
            sendError(*bridge, "Answer does not match the prompt id.");
            continue;
        }
        if (!boomerang::isValidAnswer(asked, received.value)) {
            sendError(*bridge, answerError(asked));
            continue;
        }
        if (answer) {
            *answer = received.value;
        }
        return true;
    }
}

void runServer(int humans, int bots) {
    std::vector<boomerang::Exchange> players;
    std::vector<std::shared_ptr<ClientBridge>> bridges;
    if (humans > 0) {
        auto server = listenForPlayers(humans);
        std::cout << "Waiting for " << humans << " players on port " << port << "...\n"
                  << std::flush;
        for (int i = 0; i < humans; ++i) {
            int fd;
            do {
                fd = accept(server.fd(), nullptr, nullptr);
            } while (fd < 0 && errno == EINTR);
            if (fd < 0) {
                socketError("accept");
            }
            auto bridge = std::make_shared<ClientBridge>();
            bridge->socket = std::make_shared<Socket>(fd);
            boomerang::Hello hello;
            bridge->structured = boomerang::detectHello(bridge->socket->fd(), hello);

            if (sendMessage(*bridge, "Connected as Player " + std::to_string(i) + ".\n")) {
                std::cout << "Player " << i << " connected.\n" << std::flush;
            }
            bridges.push_back(bridge);
            players.emplace_back([bridge](const boomerang::Prompt& prompt, std::string* answer) {
                return exchangeWithClient(bridge, prompt, answer);
            });
        }
    }
    std::mt19937 random(std::random_device{}());
    boomerang::play(bots, players, std::cout, random);
    for (const auto& bridge : bridges) {
        if (bridge->structured) {
            bridge->socket->sendFrame('F', boomerang::encodeFinish({"Game finished."}));
        } else {
            bridge->socket->sendFrame('F', "");
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);
    try {
        int clientArg = 1;
        bool legacy = false;
        if (clientArg < argc && trim(argv[clientArg]) == "--legacy") {
            legacy = true;
            ++clientArg;
        }
        if (argc == clientArg + 1 && !trim(argv[clientArg]).empty()) {
            const std::string host = trim(argv[clientArg]);
            const std::string choice = uiChoice();
            auto server = connectTo(host);
            if (choice == "gui") {
                return runGuiClient(std::move(server));
            }
            auto ui = makeClientUi(choice, !legacy);
            return runClientSession(server, *ui);
        }
        if (argc == 3) {
            const int humans = number(argv[1]);
            const int bots = number(argv[2]);
            if (humans < 0 || bots < 0 || humans > 4 || bots > 4 ||
                humans + bots < 2 || humans + bots > 4) {
                throw std::invalid_argument("Use nonnegative counts totaling 2–4 players.");
            }
            runServer(humans, bots);
            return 0;
        }
        std::cerr << "Usage: BoomerangAustralia <network players> <bots>\n"
                  << "       BoomerangAustralia [--legacy] <server host>\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "Boomerang Australia: " << error.what() << '\n';
        return 1;
    }
}
