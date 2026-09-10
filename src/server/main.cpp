#include <csignal>

#include "event_loop.h"
#include "server.h"

int main(int argc, char* argv[]) {
    signal(SIGPIPE, SIG_IGN);

    auto config = parseArgs(argc, argv);
    if (!config) {
        return 1;
    }

    auto listenFd = createListeningSocket(*config);
    if (!listenFd) {
        return 1;
    }

    Server server;
    EventLoop loop(server);
    if (!loop.init(*listenFd)) {
        return 1;
    }
    loop.run();
    return 0;
}
