#include "game.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace {

using boomerang::number;
using boomerang::trim;
constexpr int port = 2048;
constexpr int maxFrame = 65536;

class Socket {
public:
    explicit Socket(int fd) : fd_(fd) {}
    Socket(Socket&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    ~Socket() {
        if (fd_ >= 0) {
            close(fd_);
        }
    }

    int fd() const { return fd_; }

    bool sendFrame(char type, std::string_view payload) const {
        if (payload.size() > maxFrame) {
            return false;
        }
        const std::string header = type + std::to_string(payload.size()) + '\n';
        return sendAll(header) && sendAll(payload);
    }

    bool receiveFrame(char& type, std::string& payload) {
        std::string header;
        char byte = 0;
        while (readByte(byte) && byte != '\n') {
            if (header.size() == 7) {
                return false;
            }
            header += byte;
        }
        if (byte != '\n' || header.size() < 2) {
            return false;
        }
        type = header.front();
        const int size = number(std::string_view(header).substr(1));
        if (size < 0 || size > maxFrame) {
            return false;
        }
        payload.resize(size);
        for (char& ch : payload) {
            if (!readByte(ch)) {
                return false;
            }
        }
        return true;
    }

private:
    bool readByte(char& byte) {
        if (next_ == end_) {
            ssize_t size;
            do {
                size = recv(fd_, buffer_.data(), buffer_.size(), 0);
            } while (size < 0 && errno == EINTR);
            if (size <= 0) {
                return false;
            }
            next_ = 0;
            end_ = static_cast<std::size_t>(size);
        }
        byte = buffer_[next_++];
        return true;
    }

    bool sendAll(std::string_view bytes) const {
        while (!bytes.empty()) {
            const auto sent = send(fd_, bytes.data(), bytes.size(), 0);
            if (sent < 0 && errno == EINTR) {
                continue;
            }
            if (sent <= 0) {
                return false;
            }
            bytes.remove_prefix(static_cast<std::size_t>(sent));
        }
        return true;
    }

    int fd_;
    std::array<char, 4096> buffer_{};
    std::size_t next_{};
    std::size_t end_{};
};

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

Socket connectTo(const std::string& host) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* raw = nullptr;
    const auto service = std::to_string(port);
    const int status = getaddrinfo(host.c_str(), service.c_str(), &hints, &raw);
    if (status != 0) {
        throw std::runtime_error(gai_strerror(status));
    }
    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(raw, freeaddrinfo);
    for (auto* address = addresses.get(); address; address = address->ai_next) {
        Socket client(socket(address->ai_family, address->ai_socktype, address->ai_protocol));
        if (client.fd() >= 0 && connect(client.fd(), address->ai_addr, address->ai_addrlen) == 0) {
            return client;
        }
    }
    throw std::runtime_error("Could not connect to " + host + " on port " + service + ".");
}

int runClient(const std::string& host) {
    auto server = connectTo(host);
    char type;
    std::string message;
    while (server.receiveFrame(type, message)) {
        if (type == 'F' && message.empty()) {
            return 0;
        }
        if (type != 'Q' && type != 'M') {
            throw std::runtime_error("Unexpected server message.");
        }
        std::cout << message << std::flush;
        if (type == 'Q') {
            std::string answer;
            if (!std::getline(std::cin, answer)) {
                throw std::runtime_error("Console input closed.");
            }
            if (!server.sendFrame('A', answer)) {
                break;
            }
        }
    }
    throw std::runtime_error("Connection closed before the game ended.");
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
            return runClient(trim(argv[1]));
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
