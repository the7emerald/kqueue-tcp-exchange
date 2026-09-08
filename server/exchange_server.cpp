#include <iostream>
#include <string>
#include <cstring>
#include <vector>
#include <queue>
#include <sstream>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstdlib>
#include <cerrno>
#include <poll.h>

enum class ClientRole {
    UNKNOWN,
    TRADER,
    MARKET_DATA,
};

enum class ClientCommand {
    LOGIN,
    BUY,
    SELL,
    CANCEL,
    SUBSCRIBE,
    UNSUBSCRIBE,
    QUIT,
    UNRECOGNIZED,
};

enum class ServerReply {
    OK,
    ERROR,
    ORDER_ACCEPTED,
    ORDER_CANCELLED,
    BOUGHT,
    SOLD,
    TRADE,
};

ClientCommand parseCommand(const std::string& word) {
    if (word == "LOGIN") return ClientCommand::LOGIN;
    if (word == "BUY") return ClientCommand::BUY;
    if (word == "SELL") return ClientCommand::SELL;
    if (word == "CANCEL") return ClientCommand::CANCEL;
    if (word == "SUBSCRIBE") return ClientCommand::SUBSCRIBE;
    if (word == "UNSUBSCRIBE") return ClientCommand::UNSUBSCRIBE;
    if (word == "QUIT") return ClientCommand::QUIT;
    return ClientCommand::UNRECOGNIZED;
}

std::string toString(ServerReply reply) {
    switch (reply) {
        case ServerReply::OK: return "OK";
        case ServerReply::ERROR: return "ERROR";
        case ServerReply::ORDER_ACCEPTED: return "ORDER_ACCEPTED";
        case ServerReply::ORDER_CANCELLED: return "ORDER_CANCELLED";
        case ServerReply::BOUGHT: return "BOUGHT";
        case ServerReply::SOLD: return "SOLD";
        case ServerReply::TRADE: return "TRADE";
    }
    return "ERROR";
}

struct ClientState {
    ClientRole role = ClientRole::UNKNOWN;
    std::string username; 
};


void sendReply(int clientFd, ServerReply reply, const std::string& detail = "") {
    std::string line = toString(reply);
    if (!detail.empty()) {
        line += " " + detail;
    }
    line += "\n";
    send(clientFd, line.c_str(), line.size(), 0);
}

bool handleMessage(
    int clientId,
    int clientFd,
    const std::string& message,
    std::unordered_map<int, ClientState>& clientIdToState,
    std::unordered_map<std::string, int>& usernameToClientId,
    std::unordered_map<std::string, std::unordered_set<int>>& tickerToSubscribers
) {
    std::cout << "[client " << clientId << "] " << message << std::endl;

    std::istringstream iss(message);
    std::string commandWord;
    iss >> commandWord;

    ClientCommand command = parseCommand(commandWord);
    ClientState& state = clientIdToState[clientId];

    if (state.role == ClientRole::UNKNOWN) {
        if (command == ClientCommand::LOGIN) {
            std::string username;
            iss >> username;
            if (username.empty()) {
                sendReply(clientFd, ServerReply::ERROR, "LOGIN requires a username");
                return false;
            }

            if (usernameToClientId.count(username) > 0) {
                sendReply(clientFd, ServerReply::ERROR, "username already in use");
                return false;
            }
            state.role = ClientRole::TRADER;
            state.username = username;
            usernameToClientId[username] = clientId;

            std::cout << "Client " << clientId << " logged in as Trader \""
                      << username << "\"" << std::endl;
            sendReply(clientFd, ServerReply::OK, "logged in as " + username);
            return false;
        }

        if (command == ClientCommand::SUBSCRIBE) {
            std::string ticker;
            iss >> ticker;
            if (ticker.empty()) {
                sendReply(clientFd, ServerReply::ERROR, "SUBSCRIBE requires a ticker");
                return false;
            }
            state.role = ClientRole::MARKET_DATA;
            tickerToSubscribers[ticker].insert(clientId);
            std::cout << "Client " << clientId
                      << " is now a Market-Data client, subscribed to "
                      << ticker << std::endl;
            sendReply(clientFd, ServerReply::OK, "subscribed to " + ticker);
            return false;
        }
        sendReply(clientFd, ServerReply::ERROR, "must LOGIN or SUBSCRIBE first");
        return false;
    }

    if (state.role == ClientRole::TRADER) {
        switch (command) {
            case ClientCommand::BUY:
            case ClientCommand::SELL:
            case ClientCommand::CANCEL:
                sendReply(clientFd, ServerReply::OK);
                break;
            case ClientCommand::QUIT:
                sendReply(clientFd, ServerReply::OK, "byeeee");
                return true;
            default:
                sendReply(clientFd, ServerReply::ERROR, "invalid trader command");
                break;
        }
        return false;
    }

    if (state.role == ClientRole::MARKET_DATA) {
        switch (command) {
            case ClientCommand::SUBSCRIBE: {
                std::string ticker;
                iss >> ticker;
                if (ticker.empty()) {
                    sendReply(clientFd, ServerReply::ERROR, "SUBSCRIBE requires a ticker");
                    break;
                }
                tickerToSubscribers[ticker].insert(clientId);
                sendReply(clientFd, ServerReply::OK, "subscribed to " + ticker);
                break;
            }
            case ClientCommand::UNSUBSCRIBE: {
                std::string ticker;
                iss >> ticker;
                if (ticker.empty()) {
                    sendReply(clientFd, ServerReply::ERROR, "UNSUBSCRIBE requires a ticker");
                    break;
                }
                tickerToSubscribers[ticker].erase(clientId);
                sendReply(clientFd, ServerReply::OK, "unsubscribed from " + ticker);
                break;
            }
            case ClientCommand::QUIT:
                sendReply(clientFd, ServerReply::OK, "byeeee");
                return true;
            default:
                sendReply(clientFd, ServerReply::ERROR, "invalid market-data command");
                break;
        }
        return false;
    }

    return false;
}

const char* defaultHost = "127.0.0.1";
const int defaultPort = 5000;
const int maxClients = 10;

int main(int argc, char* argv[]) {

    //take in args
    if (argc > 3) {
        std::cerr << "Usage: " << argv[0] << " [host] [port]\n";
        return 1;
    }

    const char* host = defaultHost;
    int port = defaultPort;

    if (argc >= 2) {
        host = argv[1];
    } else {
        std::cout << "No host given, using default host " << defaultHost << "\n";
    }

    if (argc >= 3) {
        port = std::atoi(argv[2]);
    } else {
        std::cout << "No port given, using default port " << defaultPort << "\n";
    }

    //create socket
    int serverFd = socket(AF_INET, SOCK_STREAM, 0);

    if (serverFd < 0) {
        perror("socket");
        return 1;
    }
    std::cout << "Socket created"<<std::endl;
    int opt = 1;
    setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);

    //bind to host and port
    if (std::strcmp(host, "0.0.0.0") == 0) {
        serverAddr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, host, &serverAddr.sin_addr) <= 0) {
        perror("inet_pton");
        close(serverFd);
        return 1;
    }
    if (bind(serverFd,
             reinterpret_cast<struct sockaddr*>(&serverAddr),
             sizeof(serverAddr)) < 0) {
        perror("bind");
        close(serverFd);
        return 1;
    }
    std::cout << "Bind successful\n";

    //listen
    if (listen(serverFd, maxClients) < 0) {
        perror("listen");
        close(serverFd);
        return 1;
    }

    std::cout << "Server listening on " << host << ":" << port << std::endl;

    //listen to all clients using poll
    std::vector<pollfd> pollFds;
    pollFds.push_back({serverFd, POLLIN, 0});

    //maps
    std::unordered_map<int, int> fdToClientId;
    std::unordered_map<int, int> clientIdToFd;
    std::unordered_map<int, std::string> clientIdToBuffer;

    std::unordered_map<int, ClientState> clientIdToState;
    std::unordered_map<std::string, int> usernameToClientId;
    std::unordered_map<std::string, std::unordered_set<int>> tickerToSubscribers;

    int nextClientId = 1;

    while (true) {
        int ready = poll(pollFds.data(), pollFds.size(), -1);
        if (ready < 0) {
            perror("poll");
            break;
        }

        for (size_t i = 0; i < pollFds.size(); ++i) {
            if (!(pollFds[i].revents & POLLIN)) {
                continue;
            }

            //new client
            if (pollFds[i].fd == serverFd) {
                struct sockaddr_in clientAddr{};
                socklen_t clientLen = sizeof(clientAddr);

                int clientFd = accept(
                    serverFd,
                    reinterpret_cast<struct sockaddr*>(&clientAddr),
                    &clientLen
                );

                if (clientFd < 0) {
                    if (errno != ECONNABORTED && errno != EINTR) {
                        perror("accept");
                    }
                    continue;
                }

                int clientId = nextClientId++;
                fdToClientId[clientFd] = clientId;
                clientIdToFd[clientId] = clientFd;
                clientIdToState[clientId] = ClientState{};

                std::cout << "Client " << clientId << " connected (fd "
                          << clientFd << ")\n";
                pollFds.push_back({clientFd, POLLIN, 0});
                continue;
            }

            //existing client
            int clientFd = pollFds[i].fd;
            int clientId = fdToClientId[clientFd];
            char buffer[1024];
            ssize_t bytes = recv(clientFd, buffer, sizeof(buffer) - 1, 0);

            if (bytes <= 0) {
                if (bytes < 0) {
                    perror("recv");
                }
                std::cout << "Client " << clientId << " disconnected (fd "
                          << clientFd << ")\n";

                const ClientState& state = clientIdToState[clientId];
                if (state.role == ClientRole::TRADER) {
                    usernameToClientId.erase(state.username);
                }
                for (auto& pair : tickerToSubscribers) {
                    pair.second.erase(clientId);
                }
                clientIdToState.erase(clientId);

                shutdown(clientFd, SHUT_RDWR);
                close(clientFd);
                fdToClientId.erase(clientFd);
                clientIdToFd.erase(clientId);
                pollFds.erase(pollFds.begin() + i);
                i--;
                continue;
            }

            clientIdToBuffer[clientId] += std::string(buffer, bytes);
        }

        //process buffer
        std::vector<int> disconnectedClients;
        std::vector<int> quittingClients;
        for (auto& pair : clientIdToBuffer) {
            const int clientId = pair.first;
            std::string& buffer = pair.second;
            while (!buffer.empty()) {
                //find msg
                size_t msgEnd = buffer.find('\n');
                if (msgEnd == std::string::npos) {
                    break;
                }
                std::string message = buffer.substr(0, msgEnd);
                buffer.erase(0, msgEnd + 1);

                bool wantsToQuit = handleMessage(
                    clientId,
                    clientIdToFd[clientId],
                    message,
                    clientIdToState,
                    usernameToClientId,
                    tickerToSubscribers
                );

                if (wantsToQuit) {
                    quittingClients.push_back(clientId);
                    break;  // ignore anything still buffered after QUIT
                }
            }
            if(clientIdToFd.find(clientId) == clientIdToFd.end()) {
                //incomeplete buffer -- discard
                std::cout<<"Discarding incomplete buffer for client "<<clientId<<": "<<buffer<<std::endl;
                buffer.clear();
                disconnectedClients.push_back(clientId);
            }
        }
        for(auto clientId : disconnectedClients) {
            clientIdToBuffer.erase(clientId);
        }

        // Close out any client that just sent QUIT.
        for (int clientId : quittingClients) {
            auto fdIt = clientIdToFd.find(clientId);
            if (fdIt == clientIdToFd.end()) {
                continue;  // already gone (e.g. also hung up on us)
            }
            int clientFd = fdIt->second;

            std::cout << "Client " << clientId << " quit (fd "
                      << clientFd << ")\n";

            const ClientState& state = clientIdToState[clientId];
            if (state.role == ClientRole::TRADER) {
                usernameToClientId.erase(state.username);
            }
            for (auto& tickerPair : tickerToSubscribers) {
                tickerPair.second.erase(clientId);
            }
            clientIdToState.erase(clientId);
            clientIdToBuffer.erase(clientId);

            shutdown(clientFd, SHUT_RDWR);
            close(clientFd);
            fdToClientId.erase(clientFd);
            clientIdToFd.erase(clientId);

            pollFds.erase(
                std::remove_if(
                    pollFds.begin(),
                    pollFds.end(),
                    [clientFd](const pollfd& pfd) { return pfd.fd == clientFd; }
                ),
                pollFds.end()
            );
        }
    }

    //close everything
    std::cout<< "Shutting down server"<<std::endl;
    for (const pollfd& pfd : pollFds) {
        close(pfd.fd);
    }

    return 0;
}