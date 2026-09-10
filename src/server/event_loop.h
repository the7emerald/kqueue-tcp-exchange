#ifndef EVENT_LOOP_H
#define EVENT_LOOP_H

#include <optional>
#include <unordered_set>
#include <vector>

#include <sys/event.h>

#include "server.h"

struct ServerConfig {
    const char* host;
    int port;
};

std::optional<ServerConfig> parseArgs(int argc, char* argv[]);

std::optional<int> createListeningSocket(const ServerConfig& config);

class EventLoop {
public:
    explicit EventLoop(Server& server);
    ~EventLoop();

    bool init(int listenFd);
    void run();

private:
    static constexpr size_t MAX_EVENTS = 1024;
    static constexpr size_t RECV_BUFFER_BYTES = 1024;

    Server& server;
    int kq = -1;
    int listenFd = -1;
    std::unordered_set<int> clientFds;
    std::unordered_set<int> writeRegisteredFds;
    std::vector<struct kevent> eventList;

    bool registerFilter(int fd, int16_t filter, uint16_t flags, const char* what);

    void dispatchEvent(const struct kevent& event);
    void acceptClient();
    void readFromClient(int clientFd);
    void closeClient(int clientFd);
    void closeQuittingClients();
    void updateWriteInterest();
    void shutdownAll();
};

#endif
