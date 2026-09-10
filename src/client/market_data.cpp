#include "common.h"

#include <iostream>
#include <string>

bool isAllowedCommand(const std::string& command) {
    return command == "SUBSCRIBE" || command == "UNSUBSCRIBE" ||
           command == "QUIT";
}

int main(int argc, char* argv[]) {
    if (argc > 4) {
        std::cerr << "Usage: " << argv[0] << " [host] [port] [instrument]\n";
        return 1;
    }

    std::string host = (argc >= 2) ? std::string(argv[1]) : DEFAULT_HOST;

    int port = DEFAULT_PORT;
    if (argc >= 3 && !parsePort(argv[2], port)) return 1;

    std::string initialMessage;
    if (argc >= 4) {
        std::string instrument = argv[3];
        if (instrument.empty()) {
            std::cerr << "Instrument must not be empty\n";
            return 1;
        }
        initialMessage = "SUBSCRIBE " + instrument + "\n";
    }

    int sock = connectToServer(host, port);
    if (sock < 0) return 1;

    return runClient(sock, host, port, initialMessage);
}
