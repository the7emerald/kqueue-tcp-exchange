#include "common.h"

#include <iostream>
#include <string>
#include <cstring>

#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netinet/in.h>
#include <poll.h>

bool parsePort(const std::string& text, int& port) {
    try {
        size_t consumed = 0;
        int value = std::stoi(text, &consumed);
        if (consumed != text.size() || value < 1 || value > 65535) {
            throw std::invalid_argument("range");
        }
        port = value;
        return true;
    } catch (...) {
        std::cerr << "Invalid port number: " << text << "\n";
        return false;
    }
}

int connectToServer(const std::string& host, int port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, host.c_str(), &server_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(sock);
        return -1;
    }

    if (connect(
            sock,
            reinterpret_cast<struct sockaddr*>(&server_addr),
            sizeof(server_addr)) < 0) {
        perror("connect");
        close(sock);
        return -1;
    }

    return sock;
}

static bool sendAll(int sock, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        ssize_t n = send(sock, data.data() + sent, data.size() - sent, 0);
        if (n < 0) {
            perror("send");
            return false;
        }
        sent += n;
    }
    return true;
}

int runClient(int sock, const std::string& host, int port,
              const std::string& initialMessage) {
    std::cout << "Connected to exchange server at " << host << ":" << port << "\n";
    std::cout << "Type a line and press Enter to send it (no newline added, "
                 "unless you use '" << NEWLINE_MARKER << "').\n";
    std::cout << "Every '" << NEWLINE_MARKER
              << "' you type becomes a real newline byte in what's sent, so "
                 "e.g. \"LOGIN a" << NEWLINE_MARKER << "\" sends a complete "
                 "message, and \"LOGIN a" << NEWLINE_MARKER
              << "BUY X 1 1" << NEWLINE_MARKER
              << "\" sends two complete messages in one go.\n";
    std::cout << "Text with no '" << NEWLINE_MARKER
              << "' is sent as-is with no newline, so the server must "
                 "buffer it until more arrives.\n";
    std::cout << "Press Ctrl-D to quit.\n\n";

    if (!initialMessage.empty()) {
        std::cout << "Sending " << initialMessage.size() << " bytes: "
                  << initialMessage;
        if (initialMessage.back() != '\n') std::cout << '\n';
        if (!sendAll(sock, initialMessage)) {
            close(sock);
            return 1;
        }
    }

    // Multiplex stdin (what we type) and the socket (what the server sends
    // back) on one thread with poll(), so neither blocks the other.
    struct pollfd fds[2];
    fds[0].fd = STDIN_FILENO;
    fds[0].events = POLLIN;
    fds[1].fd = sock;
    fds[1].events = POLLIN;

    bool running = true;
    std::string input_buffer;  // typed text not yet split into a full line

    while (running) {
        int ready = poll(fds, 2, -1);

        if (ready < 0) {
            perror("poll");
            break;
        }

        // Server sent us something.
        if (fds[1].revents & POLLIN) {
            char buffer[1024];
            ssize_t bytes = recv(sock, buffer, sizeof(buffer) - 1, 0);

            if (bytes == 0) {
                std::cout << "Server closed the connection\n";
                break;
            }

            if (bytes < 0) {
                perror("recv");
                break;
            }

            buffer[bytes] = '\0';
            std::cout << "Received: " << buffer;
            if (buffer[bytes - 1] != '\n') {
                std::cout << '\n';
            }
        }

        // We typed something. Read raw bytes ourselves (rather than through
        // std::cin) so what poll() sees ready on the fd and what we actually
        // consume stay in lockstep - std::cin can silently buffer ahead of
        // what poll() knows about, which leaves later lines stuck unread.
        if (fds[0].revents & POLLIN) {
            char chunk[1024];
            ssize_t bytes = read(STDIN_FILENO, chunk, sizeof(chunk));

            if (bytes <= 0) {
                std::cout << "\nInput closed, disconnecting\n";
                running = false;
            } else {
                input_buffer.append(chunk, bytes);

                size_t line_end;
                while ((line_end = input_buffer.find('\n')) != std::string::npos) {
                    std::string line = input_buffer.substr(0, line_end);
                    input_buffer.erase(0, line_end + 1);

                    // Turn every '@' into a real newline byte.
                    std::string to_send = line;
                    for (char& c : to_send) {
                        if (c == NEWLINE_MARKER) {
                            c = '\n';
                        }
                    }

                    std::cout << "Sending " << to_send.size() << " bytes: "
                              << to_send << "\n";

                    if (!sendAll(sock, to_send)) {
                        running = false;
                        break;
                    }
                }
            }
        }
    }

    close(sock);
    return 0;
}
