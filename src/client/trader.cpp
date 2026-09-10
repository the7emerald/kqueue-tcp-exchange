#include "common.h"

#include <iostream>
#include <string>

bool isAllowedCommand(const std::string& command) {
    return command == "LOGIN" || command == "BUY" || command == "SELL" ||
           command == "CANCEL" || command == "QUIT";
}

int main(int argc, char* argv[]) {
    if (argc > 4) {
        std::cerr << "Usage: " << argv[0] << " [host] [port] [username]\n";
        return 1;
    }

    std::string host = (argc >= 2) ? std::string(argv[1]) : DEFAULT_HOST;

    int port = DEFAULT_PORT;
    if (argc >= 3 && !parsePort(argv[2], port)) return 1;

    std::string initialMessage;
    if (argc >= 4) {
        std::string username = argv[3];
        if (username.empty()) {
            std::cerr << "Username must not be empty\n";
            return 1;
        }
        initialMessage = "LOGIN " + username + "\n";
    }

    int sock = connectToServer(host, port);
    if (sock < 0) return 1;

    return runClient(sock, host, port, initialMessage);
}
