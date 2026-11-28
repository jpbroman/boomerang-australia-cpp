#include "client_session.hpp"
#include "client_ui.hpp"
#include "game.hpp"
#include "gui_app.hpp"
#include "socket.hpp"
#include "terminal_ui.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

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

std::unique_ptr<ClientUi> makeClientUi(const std::string& choice) {
    if (choice == "terminal") {
        return std::make_unique<TerminalUi>();
    }
    throw std::runtime_error(
        "Unknown UI '" + choice + "'. Use 'terminal' or 'gui'.");
}

void runServer(int humans, int bots) {
    std::vector<boomerang::Exchange> players;
    std::vector<std::shared_ptr<Socket>> clients;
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
            Socket peer(fd);
            auto client = std::make_shared<Socket>(std::move(peer));
            if (client->sendFrame('M', "Connected as Player " + std::to_string(i) + ".\n")) {
                std::cout << "Player " << i << " connected.\n" << std::flush;
            }
            clients.push_back(client);
            players.emplace_back([client](std::string_view message, std::string* answer) {
                if (!client->sendFrame(answer ? 'Q' : 'M', message)) {
                    return false;
                }
                char type;
                return !answer || (client->receiveFrame(type, *answer) && type == 'A');
            });
        }
    }
    std::mt19937 random(std::random_device{}());
    boomerang::play(bots, players, std::cout, random);
    for (const auto& client : clients) {
        client->sendFrame('F', "");
    }
}

} // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);
    try {
        if (argc == 2 && !trim(argv[1]).empty()) {
            const std::string host = trim(argv[1]);
            const std::string choice = uiChoice();
            auto server = connectTo(host);
            if (choice == "gui") {
                return runGuiClient(std::move(server));
            }
            auto ui = makeClientUi(choice);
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
                  << "       BoomerangAustralia <server host>\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "Boomerang Australia: " << error.what() << '\n';
        return 1;
    }
}
