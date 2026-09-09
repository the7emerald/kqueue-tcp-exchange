#include <iostream>
#include <string>
#include <cstring>
#include <vector>
#include <queue>
#include <sstream>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <optional>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstdlib>
#include <cerrno>
#include <csignal>
#include <climits>
#include <sys/event.h>
#include <sys/time.h>

#include "common.h"
#include "order_book.h"

enum Ticker
{
    JNST,
    IMCT,
};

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
    std::string buffer;
};

class Server {
    std::unordered_map<int,ClientState> fdToClientState;
    std::unordered_set<std::string> usernames;
    std::unordered_map<std::string, std::unordered_set<int>> tickerToSubscribers;
    std::vector<Orderbook> orderbooks;
    int nextOrderId = 0;

    bool isValidTicker(const std::string& ticker) {
        return ticker == "JNST" || ticker == "IMCT";
    }
    bool isValidUsername(const std::string& username) {
        return !username.empty() && usernames.find(username) == usernames.end();
    }

    bool isInt(std::string s) {
        return !s.empty() && std::all_of(s.begin(), s.end(), ::isdigit);
    }

    std::optional<int> parseInt(const std::string& s) {
        if (!isInt(s)) {
            return std::nullopt;
        }
        long long value = std::stoll(s);
        if (value < 0 || value > INT_MAX) {
            return std::nullopt;
        }
        return static_cast<int>(value);
    }

    std::optional<int> parsePriceQuantity(const std::string& s) {
        auto valueOpt = parseInt(s);
        if (!valueOpt || *valueOpt <= 0) {
            return std::nullopt;
        }
        return valueOpt;
    }

    std::optional<int> parseOrderId(const std::string& s) {
        return parseInt(s);
    }

    bool subscribe(int clientFd, const std::string& ticker) {
        if (!isValidTicker(ticker)) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
            return false;
        }
        tickerToSubscribers[ticker].insert(clientFd);
        sendReply(clientFd, ServerReply::OK);
        return true;
    }

    bool handleUnknown(int clientFd, ClientCommand command, std::istringstream& iss) {
        if (command == ClientCommand::LOGIN) {
            std::string username;
            iss >> username;
            if (!isValidUsername(username)) {
                sendReply(clientFd, ServerReply::ERROR, "Empty or already used username");
                return false;
            }
            fdToClientState[clientFd].role = ClientRole::TRADER;
            fdToClientState[clientFd].username = username;
            usernames.insert(username);
            sendReply(clientFd, ServerReply::OK);
            return false;
        }

        if (command == ClientCommand::SUBSCRIBE) {
            std::string ticker;
            iss >> ticker;
            bool success = subscribe(clientFd, ticker);
            if (success) fdToClientState[clientFd].role = ClientRole::MARKET_DATA;
            return success;
        }
        sendReply(clientFd, ServerReply::ERROR, "Must LOGIN or SUBSCRIBE first");
        return false;
    }

    bool placeOrder(int clientFd, ClientCommand command, std::istringstream& iss) {
        std::string ticker;
        iss >> ticker;
        if (!isValidTicker(ticker)) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
            return false;
        }
        Ticker tickerEnum = (ticker == "JNST") ? Ticker::JNST : Ticker::IMCT;

        std::string priceStr, quantityStr;
        iss >> priceStr >> quantityStr;
        auto priceOpt = parsePriceQuantity(priceStr);
        auto quantityOpt = parsePriceQuantity(quantityStr);
        if (!priceOpt || !quantityOpt) {
            sendReply(clientFd, ServerReply::ERROR, "Price and quantity must be positive integers");
            return false;
        }
        int price = *priceOpt;
        int quantity = *quantityOpt;

        Order order(
            (command == ClientCommand::BUY) ? Side::BUY : Side::SELL,
            fdToClientState[clientFd].username,
            nextOrderId++,
            price,
            quantity
        );
        sendReply(clientFd, ServerReply::ORDER_ACCEPTED, std::to_string(order.orderId));

        int tradedQuantity = 0;
        std::unordered_map<std::string, int> counterpartyMap;
        std::vector<Trade> trades = orderbooks[tickerEnum].addOrder(order);
        for (const Trade& trade : trades) {
            tradedQuantity += trade.quantity;
            if (trade.buyer == fdToClientState[clientFd].username) {
                counterpartyMap[trade.seller] += trade.quantity;
            } else {
                counterpartyMap[trade.buyer] += trade.quantity;
            }
        }

        if (tradedQuantity > 0) {
            std::string tradeDetails = ticker + " " + std::to_string(tradedQuantity) + " " + std::to_string(price);
            sendReply(clientFd, ServerReply::TRADE, tradeDetails);
            for (const auto& [counterparty, qty] : counterpartyMap) {
                std::string counterpartyDetails = ticker + " " + std::to_string(qty) + " " + std::to_string(price);
                sendReply(clientFd, ServerReply::TRADE, counterpartyDetails);
            }
            for (int subscriberFd : tickerToSubscribers[ticker]) {
                sendReply(subscriberFd, ServerReply::TRADE, tradeDetails);
            }
        }
    }

    bool cancelOrder(int clientFd, std::istringstream& iss) {
        std::string orderIdStr;
        iss >> orderIdStr;
        auto orderIdOpt = parseOrderId(orderIdStr);
        if (!orderIdOpt) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid order ID");
            return false;
        }
        int orderId = *orderIdOpt;

        bool cancelled = false;
        for (auto& orderbook : orderbooks) {
            if (orderbook.cancelOrder(orderId)) {
                cancelled = true;
                break;
            }
        }

        if (cancelled) {
            sendReply(clientFd, ServerReply::ORDER_CANCELLED, std::to_string(orderId));
        } else {
            sendReply(clientFd, ServerReply::ERROR, "Order ID not found");
        }
        return cancelled;
    }

    bool handleTrader(int clientFd, ClientCommand command, std::istringstream& iss) {
        switch (command) {
            case ClientCommand::BUY: 
            case ClientCommand::SELL: {
                return placeOrder(clientFd, command, iss);
                break;
            }
            case ClientCommand::CANCEL:
                return cancelOrder(clientFd, iss);
                break;
            case ClientCommand::QUIT:
                sendReply(clientFd, ServerReply::OK);
                return true;
            default:
                sendReply(clientFd, ServerReply::ERROR, "Invalid trader command");
                break;
        }
        return false;
    }

    void sendReply(int clientFd, ServerReply reply, const std::string& detail = "") {
    std::string line = toString(reply);
    if (!detail.empty()) {
        line += " " + detail;
    }
    line += "\n";
    send(clientFd, line.c_str(), line.size(), 0);
}

public:

    bool handleMessage(int clientFd, const std::string& message) {
        std::cout << "[client " << clientFd << "] " << message << std::endl;

        std::istringstream iss(message);
        std::string commandWord;
        iss >> commandWord;

        ClientCommand command = parseCommand(commandWord);
        ClientState& state = fdToClientState[clientFd];

        if (state.role == ClientRole::UNKNOWN) {
            return handleUnknown(clientFd, command, iss);
        }

        // Handle commands for TRADER and MARKET_DATA roles here...

        return false; // Default case
    }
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
    int clientFd,
    const std::string& message,
    std::unordered_map<int, ClientState>& fdToClientState,
    std::unordered_set<std::string>& usernames,
    std::unordered_map<std::string, std::unordered_set<int>>& tickerToSubscribers
) {
    std::cout << "[client " << clientFd << "] " << message << std::endl;

    std::istringstream iss(message);
    std::string commandWord;
    iss >> commandWord;

    ClientCommand command = parseCommand(commandWord);
    ClientState& state = fdToClientState[clientFd];

    if (state.role == ClientRole::UNKNOWN) {
        if (command == ClientCommand::LOGIN) {
            std::string username;
            iss >> username;
            if (username.empty()) {
                sendReply(clientFd, ServerReply::ERROR, "LOGIN requires a username");
                return false;
            }

            if (usernames.count(username) > 0) {
                sendReply(clientFd, ServerReply::ERROR, "username already in use");
                return false;
            }
            state.role = ClientRole::TRADER;
            state.username = username;
            usernames.insert(username);

            std::cout << "Client " << clientFd << " logged in as Trader \""
                      << username << "\"" << std::endl;
            sendReply(clientFd, ServerReply::OK);
            return false;
        }

        if (command == ClientCommand::SUBSCRIBE) {
            std::string ticker;
            iss >> ticker;
            if (ticker.empty()) {
                sendReply(clientFd, ServerReply::ERROR, "SUBSCRIBE requires a ticker");
                return false;
            }
            if (ticker != "JNST" && ticker != "IMCT") {
                sendReply(clientFd, ServerReply::ERROR, "ticker is invalid.");
                return false;
            }
            state.role = ClientRole::MARKET_DATA;
            tickerToSubscribers[ticker].insert(clientFd);
            std::cout << "Client " << clientFd
                      << " is now a Market-Data client, subscribed to "
                      << ticker << std::endl;
            sendReply(clientFd, ServerReply::OK);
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
                sendReply(clientFd, ServerReply::OK);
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
                if (ticker != "JNST" && ticker != "IMCT") {
                    sendReply(clientFd, ServerReply::ERROR, "ticker is invalid.");
                    break;
                }
                tickerToSubscribers[ticker].insert(clientFd);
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
                if (ticker != "JNST" && ticker != "IMCT") {
                    sendReply(clientFd, ServerReply::ERROR, "ticker is invalid.");
                    break;
                }
                tickerToSubscribers[ticker].erase(clientFd);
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

const char* DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;
const int MAX_CLIENTS = 10;

std::optional<int> setup(int argc, char* argv[]){
//take in args
    if (argc > 3) {
        std::cerr << "Usage: " << argv[0] << " [host] [port]\n";
        return std::nullopt;
    }

    const char* host = DEFAULT_HOST;
    int port = DEFAULT_PORT;

    if (argc >= 2) {
        host = argv[1];
    } else {
        std::cout << "No host given, using default host " << DEFAULT_HOST << "\n";
    }

    if (argc >= 3) {
        port = std::atoi(argv[2]);
    } else {
        std::cout << "No port given, using default port " << DEFAULT_PORT << "\n";
    }

    //create socket
    int serverFd = socket(AF_INET, SOCK_STREAM, 0);

    if (serverFd < 0) {
        perror("socket");
        return std::nullopt;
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
        return std::nullopt;
    }
    if (bind(serverFd,
             reinterpret_cast<struct sockaddr*>(&serverAddr),
             sizeof(serverAddr)) < 0) {
        perror("bind");
        close(serverFd);
        return std::nullopt;
    }
    std::cout << "Bind successful\n";

    //listen
    if (listen(serverFd, MAX_CLIENTS) < 0) {
        perror("listen");
        close(serverFd);
        return std::nullopt;
    }

    std::cout << "Server listening on " << host << ":" << port << std::endl;
    return serverFd;
}

int main(int argc, char* argv[]) {
    // A send() to a client that has already reset/closed its side can
    // raise SIGPIPE; the default handler would kill the whole server over
    // one bad client, so ignore it and let send() fail with EPIPE instead.
    signal(SIGPIPE, SIG_IGN);

    auto serverFdOut = setup(argc, argv);
    if (!serverFdOut) {
        return 1;
    }
    
    int serverFd = *serverFdOut;
    
    //use kqueue
    int kq = kqueue();
    if (kq < 0) {
        perror("kqueue");
        close(serverFd);
        return 1;
    }

    struct kevent serverChange{};
    EV_SET(&serverChange, serverFd, EVFILT_READ, EV_ADD, 0, 0, nullptr);
    if (kevent(kq, &serverChange, 1, nullptr, 0, nullptr) < 0) {
        perror("kevent (register server)");
        close(serverFd);
        close(kq);
        return 1;
    }

    std::unordered_set<int> clientFds;
    std::vector<struct kevent> eventList(64);

    //maps
    std::unordered_map<int,ClientState> fdToClientState;
    std::unordered_set<std::string> usernames;
    std::unordered_map<std::string, std::unordered_set<int>> tickerToSubscribers;

    while (true) {
        int ready = kevent(kq, nullptr, 0, eventList.data(), static_cast<int>(eventList.size()), nullptr);
        //error in kevent
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("kevent");
            break;
        }
        std::vector<int> quittingClients;
        for (int n = 0; n < ready; ++n) {
            int fd = static_cast<int>(eventList[n].ident);

            //new client
            if (fd == serverFd) {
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

                struct kevent clientChange{};
                EV_SET(&clientChange, clientFd, EVFILT_READ, EV_ADD, 0, 0, nullptr);
                if (kevent(kq, &clientChange, 1, nullptr, 0, nullptr) < 0) {
                    perror("kevent (register client)");
                    close(clientFd);
                    continue;
                }

                std::cout << "Client connected (fd "
                          << clientFd << ")\n";
                clientFds.insert(clientFd);
                continue;
            }

            //existing client
            int clientFd = fd;
            char buffer[1024];
            ssize_t bytes = recv(clientFd, buffer, sizeof(buffer) - 1, 0);

            //disconnected client
            if (bytes <= 0) {
                //error -- still proceed to disconnect
                if (bytes < 0) {
                    perror("recv");
                }
                std::cout << "Client disconnected (fd "
                          << clientFd << ")\n";

                const ClientState& state = fdToClientState[clientFd];
                if (state.role == ClientRole::TRADER) {
                    usernames.erase(state.username);
                }
                else if(state.role == ClientRole::MARKET_DATA) {
                    for (auto& pair : tickerToSubscribers) {
                        pair.second.erase(clientFd);
                    }
                }
                fdToClientState.erase(clientFd);
                close(clientFd);
                clientFds.erase(clientFd);
                continue;
            }
            std::cout << "recv() on fd " << clientFd << ": " << bytes
                      << " bytes: [" << std::string(buffer, bytes) << "]\n";

            fdToClientState[clientFd].buffer += std::string(buffer, bytes);
        }

        //process buffer
        for (auto& pair : fdToClientState) {
            int clientFd = pair.first;
            std::string& buffer = pair.second.buffer;
            while (!buffer.empty()) {
                //find msg
                size_t msgEnd = buffer.find('\n');
                if (msgEnd == std::string::npos) {
                    break;
                }
                std::string message = buffer.substr(0, msgEnd);
                buffer.erase(0, msgEnd + 1);

                bool wantsToQuit = handleMessage(
                    clientFd,
                    message,
                    fdToClientState,
                    usernames,
                    tickerToSubscribers
                );

                if (wantsToQuit) {
                    quittingClients.push_back(clientFd);
                    std::cout<<"Discarding incomplete buffer for client "<<clientFd<<": "<<buffer<<std::endl;
                    buffer.clear();
                    break;  // ignore anything still buffered after QUIT
                }
            }
        }
        // Close out any client that just sent QUIT.
        for (int clientFd : quittingClients) {
            std::cout << "Client quit (fd "
                      << clientFd << ")\n";

            const ClientState& state = fdToClientState[clientFd];
            if (state.role == ClientRole::TRADER) {
                usernames.erase(state.username);
            }
            else{
            for (auto& tickerPair : tickerToSubscribers) {
                    tickerPair.second.erase(clientFd);
                }
            }
            fdToClientState.erase(clientFd);
            shutdown(clientFd, SHUT_RDWR);
            close(clientFd);
            clientFds.erase(clientFd);
        }
    }

    //close everything
    std::cout<< "Shutting down server"<<std::endl;
    for (int clientFd : clientFds) {
        close(clientFd);
    }
    close(serverFd);
    close(kq);

    return 0;
}