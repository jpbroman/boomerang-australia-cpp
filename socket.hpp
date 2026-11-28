#pragma once

#include "game.hpp"

#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

constexpr int port = 2048;
constexpr int maxFrame = 65536;

// Length-prefixed text frames: "<type><length>\n<payload>".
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
        const int size = boomerang::number(std::string_view(header).substr(1));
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
