#include "event_loop.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
const char* DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;
const int LISTEN_BACKLOG = 4096;
}

std::optional<ServerConfig> parseArgs(int argc, char* argv[]) {
    if (argc > 3) {
        std::cerr << "Usage: " << argv[0] << " [host] [port]\n";
        return std::nullopt;
    }

    ServerConfig config{DEFAULT_HOST, DEFAULT_PORT};

    if (argc >= 2) {
        config.host = argv[1];
    } else {
        std::cout << "No host given, using default host " << DEFAULT_HOST << "\n";
    }

    if (argc >= 3) {
        config.port = std::atoi(argv[2]);
    } else {
        std::cout << "No port given, using default port " << DEFAULT_PORT << "\n";
    }
    return config;
}

std::optional<int> createListeningSocket(const ServerConfig& config) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return std::nullopt;
    }
    std::cout << "Socket created" << std::endl;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(config.port);

    if (std::strcmp(config.host, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, config.host, &addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(fd);
        return std::nullopt;
    }

    if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return std::nullopt;
    }
    std::cout << "Bind successful\n";

    if (listen(fd, LISTEN_BACKLOG) < 0) {
        perror("listen");
        close(fd);
        return std::nullopt;
    }

    std::cout << "Server listening on " << config.host << ":" << config.port << std::endl;
    return fd;
}

EventLoop::EventLoop(Server& server) : server(server), eventList(MAX_EVENTS) {}

EventLoop::~EventLoop() {
    shutdownAll();
}

bool EventLoop::registerFilter(int fd, int16_t filter, uint16_t flags, const char* what) {
    struct kevent change{};
    EV_SET(&change, fd, filter, flags, 0, 0, nullptr);
    if (kevent(kq, &change, 1, nullptr, 0, nullptr) < 0) {
        std::string msg = std::string("kevent (") + what + ")";
        perror(msg.c_str());
        return false;
    }
    return true;
}

bool EventLoop::init(int fd) {
    listenFd = fd;

    kq = kqueue();
    if (kq < 0) {
        perror("kqueue");
        return false;
    }
    return registerFilter(listenFd, EVFILT_READ, EV_ADD, "register server");
}

void EventLoop::run() {
    while (true) {
        int ready = kevent(kq, nullptr, 0, eventList.data(),
                           static_cast<int>(eventList.size()), nullptr);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("kevent");
            break;
        }

        server.clearActiveFds();
        for (int n = 0; n < ready; ++n) {
            dispatchEvent(eventList[n]);
        }
        closeQuittingClients();
        updateWriteInterest();
    }
}

void EventLoop::dispatchEvent(const struct kevent& event) {
    int fd = static_cast<int>(event.ident);

    if (event.filter == EVFILT_WRITE) {
        server.flushOutput(fd);
        server.markActive(fd);
    } else if (fd == listenFd) {
        acceptClient();
    } else {
        readFromClient(fd);
    }
}

void EventLoop::acceptClient() {
    struct sockaddr_in clientAddr{};
    socklen_t clientLen = sizeof(clientAddr);

    int clientFd = accept(listenFd, reinterpret_cast<struct sockaddr*>(&clientAddr), &clientLen);
    if (clientFd < 0) {
        if (errno != ECONNABORTED && errno != EINTR) {
            perror("accept");
        }
        return;
    }

    if (!registerFilter(clientFd, EVFILT_READ, EV_ADD, "register client")) {
        close(clientFd);
        return;
    }

    std::cout << "Client connected (fd " << clientFd << ")\n";
    clientFds.insert(clientFd);
    server.addClient(clientFd);
}

void EventLoop::readFromClient(int clientFd) {
    char buffer[RECV_BUFFER_BYTES];
    ssize_t bytes = recv(clientFd, buffer, sizeof(buffer), 0);

    if (bytes <= 0) {
        if (bytes < 0) {
            perror("recv");
        }
        std::cout << "Client disconnected (fd " << clientFd << ")\n";
        server.removeClient(clientFd);
        closeClient(clientFd);
        return;
    }

    std::cout << "recv() on fd " << clientFd << ": " << bytes << " bytes: ["
              << std::string(buffer, bytes) << "]\n";
    server.appendData(clientFd, buffer, static_cast<size_t>(bytes));
    server.markActive(clientFd);
}

void EventLoop::closeClient(int clientFd) {
    close(clientFd);
    clientFds.erase(clientFd);
    writeRegisteredFds.erase(clientFd);
}

void EventLoop::closeQuittingClients() {
    for (int clientFd : server.processBuffers()) {
        std::cout << "Client quit (fd " << clientFd << ")\n";
        shutdown(clientFd, SHUT_RDWR);
        closeClient(clientFd);
    }
}

void EventLoop::updateWriteInterest() {
    for (int clientFd : server.getActiveFds()) {
        if (clientFds.count(clientFd) == 0) {
            continue; // already closed
        }
        bool pending = server.hasPendingOutput(clientFd);
        bool registered = writeRegisteredFds.count(clientFd) > 0;
        if (pending == registered) {
            continue;
        }

        if (!registerFilter(clientFd, EVFILT_WRITE, pending ? EV_ADD : EV_DELETE, "write filter")) {
            continue;
        }
        if (pending) {
            writeRegisteredFds.insert(clientFd);
        } else {
            writeRegisteredFds.erase(clientFd);
        }
    }
}

void EventLoop::shutdownAll() {
    std::cout << "Shutting down server" << std::endl;
    for (int clientFd : clientFds) {
        close(clientFd);
    }
    clientFds.clear();
    if (listenFd >= 0) {
        close(listenFd);
        listenFd = -1;
    }
    if (kq >= 0) {
        close(kq);
        kq = -1;
    }
}
