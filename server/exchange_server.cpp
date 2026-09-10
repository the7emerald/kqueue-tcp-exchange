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
#include "parser.h"

enum class ClientRole {
    UNKNOWN,
    TRADER,
    MARKET_DATA,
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
    std::string outBuffer;
};

class Server {
private:
    const size_t MAX_OUT_BUFFER_BYTES = 1 * 1024 * 1024;
    Parser parser;

    std::unordered_map<int,ClientState> fdToClientState;
    std::unordered_map<UserId, int> usernameToFd;
    std::unordered_map<Ticker, std::unordered_set<int>> tickerToSubscribers;
    std::vector<Orderbook> orderbooks;
    std::vector<int> activeFds;

    int nextOrderId = 0;

    void cropOutBuffer(int clientFd, ClientState& state) {
        size_t cutoff = state.outBuffer.rfind('\n', MAX_OUT_BUFFER_BYTES - 1);
        size_t keep = (cutoff == std::string::npos) ? 0 : cutoff + 1;
        size_t droppedBytes = state.outBuffer.size() - keep;

        state.outBuffer.erase(keep);
        std::cout << "Client " << clientFd << " is slow: dropped " << droppedBytes<<std::endl;
    }

    void queueSend(int clientFd, const std::string& data) {
        auto it = fdToClientState.find(clientFd);
        if (it == fdToClientState.end()) {
            return;
        }
        ClientState& state = it->second;
        activeFds.push_back(clientFd);

        if (state.outBuffer.empty()) {
            ssize_t sent = send(clientFd, data.data(), data.size(), MSG_DONTWAIT);
            if (sent == static_cast<ssize_t>(data.size())) {
                return;
            }
            if (sent < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    return; //genuine connection issue -- exit karo
                }
                sent = 0; //sent buffer types issue
            }
            state.outBuffer.append(data, static_cast<size_t>(sent), std::string::npos);
        } else {
            state.outBuffer += data;
        }

        if (state.outBuffer.size() > MAX_OUT_BUFFER_BYTES) {
            cropOutBuffer(clientFd, state);
        }
    }

    void sendReply(int clientFd, ServerReply reply, const std::string& detail = "") {
        std::string line = toString(reply);
        if (!detail.empty()) {
            line += " " + detail;
        }
        line += "\n";
        queueSend(clientFd, line);
    }

    void notifyUser(const UserId& userId, ServerReply reply, const std::string& detail) {
        auto it = usernameToFd.find(userId);
        if (it == usernameToFd.end()) {
            return;
        }
        sendReply(it->second, reply, detail);
    }
    
    bool isValidUsername(const std::string& username) {
        bool isValid = true;
        for (char c : username) {
            if (!std::isalnum(c) && c != '_') {
                isValid = false;
                break;
            }
        }
        return isValid && !username.empty() && usernameToFd.find(username) == usernameToFd.end();
    }

    bool subscribe(int clientFd, std::istringstream& iss) {
        auto ticker = parser.parseTicker(iss);
        if (!ticker) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
            return false;
        }
        
        tickerToSubscribers[*ticker].insert(clientFd);
        sendReply(clientFd, ServerReply::OK);
        return true;
    }

    bool unsubscribe(int clientFd, std::istringstream& iss) {
        auto ticker = parser.parseTicker(iss);
        if (!ticker) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
            return false;
        }

        tickerToSubscribers[*ticker].erase(clientFd);
        sendReply(clientFd, ServerReply::OK);
        return true;
    }

    bool login(int clientFd, std::istringstream& iss) {
        auto username = parser.parseUsername(iss);
        if (!username || !isValidUsername(*username)) {
            sendReply(clientFd, ServerReply::ERROR, "Empty or already used username");
            return false;
        }
        fdToClientState[clientFd].role = ClientRole::TRADER;
        fdToClientState[clientFd].username = *username;
        usernameToFd[*username] = clientFd;
        sendReply(clientFd, ServerReply::OK);
        return true;
    }

    bool handleUnknown(int clientFd, ClientCommand command, std::istringstream& iss) {
        if (command == ClientCommand::LOGIN) {
            login(clientFd, iss);
            return false;
        }
        if (command == ClientCommand::SUBSCRIBE) {
            if (subscribe(clientFd, iss)) {
                fdToClientState[clientFd].role = ClientRole::MARKET_DATA;
            }
            return false;
        }
        if (command == ClientCommand::QUIT) return quit(clientFd);

        sendReply(clientFd, ServerReply::ERROR, "Must LOGIN or SUBSCRIBE first");
        return false;
    }

    bool placeOrder(int clientFd, ClientCommand command, std::istringstream& iss) {
        ClientState& state = fdToClientState[clientFd];
        if (state.role != ClientRole::TRADER) {
            sendReply(clientFd, ServerReply::ERROR, "Must be a trader");
            return false;
        }

        auto orderRequest = parser.parseOrderRequest(iss);
        if (!orderRequest) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid order request");
            return false;
        }
        Order order(
            command == ClientCommand::BUY ? Side::BUY : Side::SELL,
            state.username,
            nextOrderId++,
            orderRequest->price,
            orderRequest->quantity
        );

        sendReply(clientFd, ServerReply::ORDER_ACCEPTED, std::to_string(order.orderId));

        std::vector<Trade> trades = orderbooks[orderRequest->ticker].addOrder(order);

        const std::string instrument = (orderRequest->ticker == Ticker::JNST) ? "JNST" : "IMCT";
        int tradedQuantity = 0;
        std::unordered_map<UserId, int> userToTradedQuantity;
        for (const Trade &trade : trades) {
            tradedQuantity += trade.quantity;
            if (order.side == Side::BUY) {
                userToTradedQuantity[trade.seller] += trade.quantity;
            } else {
                userToTradedQuantity[trade.buyer] += trade.quantity;
            }
        }

        notifyUser(state.username, (order.side == Side::BUY) ? ServerReply::BOUGHT : ServerReply::SOLD,
                   instrument + " " + std::to_string(tradedQuantity) + " " + std::to_string(order.price));

        for (const Trade &trade : trades)
        {
            std::string detail = instrument + " " + std::to_string(trade.quantity) +
                                 " " + std::to_string(trade.price);

            if (order.side == Side::BUY) {
                notifyUser(trade.seller, ServerReply::SOLD, detail);
            } else {
                notifyUser(trade.buyer, ServerReply::BOUGHT, detail);
            }
        }
        
        for (const auto &user : tickerToSubscribers[orderRequest->ticker]) {
            sendReply(user, ServerReply::TRADE, instrument + " " + std::to_string(tradedQuantity) + " " + std::to_string(order.price));
        }
        return true;
    }

    bool cancelOrder(int clientFd, std::istringstream& iss) {
        auto orderIdOpt = parser.parseOrderId(iss);
        if (!orderIdOpt) {
            sendReply(clientFd, ServerReply::ERROR, "Invalid order ID");
            return false;
        }
        int orderId = *orderIdOpt;
        const UserId& userId = fdToClientState[clientFd].username;

        bool cancelled = false;
        for (auto& orderbook : orderbooks) {
            if (orderbook.cancelOrder(orderId, userId)) {
                cancelled = true;
                break;
            }
        }

        if (cancelled) {
            sendReply(clientFd, ServerReply::ORDER_CANCELLED, std::to_string(orderId));
        } else {
            sendReply(clientFd, ServerReply::ERROR, "No such open order for this trader");
        }
        return cancelled;
    }

    bool quit(int clientFd) {
        sendReply(clientFd, ServerReply::OK);
        return true;
    }

    bool handleTrader(int clientFd, ClientCommand command, std::istringstream& iss) {
        switch (command) {
            case ClientCommand::BUY: 
            case ClientCommand::SELL:
                placeOrder(clientFd, command, iss);
                return false;
            case ClientCommand::CANCEL:
                cancelOrder(clientFd, iss);
                return false;
            case ClientCommand::QUIT:
                return quit(clientFd);
            default:
                sendReply(clientFd, ServerReply::ERROR, "Invalid trader command");
                return false;
        }
    }
    
    bool handleMarketData(int clientFd, ClientCommand command, std::istringstream& iss) {
        switch (command) {
            case ClientCommand::SUBSCRIBE:
                subscribe(clientFd, iss);
                return false;
            case ClientCommand::UNSUBSCRIBE:
                unsubscribe(clientFd, iss);
                return false;
            case ClientCommand::QUIT:
                return quit(clientFd);
            default:
                sendReply(clientFd, ServerReply::ERROR, "Invalid market data command");
                return false;
            }
    }

    bool handleMessage(int clientFd, const std::string& message) {
        std::cout << "[client " << clientFd << "] " << message << std::endl;

        std::istringstream iss(message);
        auto command = parser.parseCommand(iss);
        ClientState& state = fdToClientState[clientFd];

        if (!command) {
            sendReply(clientFd, ServerReply::ERROR, "Unrecognized command");
            return false;
        }

        if (state.role == ClientRole::UNKNOWN) return handleUnknown(clientFd, *command, iss);
        if (state.role == ClientRole::TRADER) return handleTrader(clientFd, *command, iss);
        if (state.role == ClientRole::MARKET_DATA) return handleMarketData(clientFd, *command, iss);

        return false;
    }

public:
    Server() : orderbooks(Ticker::TICKER_COUNT) {}

    void addClient(int clientFd) {
        fdToClientState[clientFd] = ClientState{};
    }

    void removeClient(int clientFd) {
        auto it = fdToClientState.find(clientFd);
        if (it == fdToClientState.end()) {
            return;
        }
        if (it->second.role == ClientRole::TRADER) {
            usernameToFd.erase(it->second.username);
        }
        for (auto& pair : tickerToSubscribers) {
            pair.second.erase(clientFd);
        }
        fdToClientState.erase(it);
    }

    void appendData(int clientFd, const char* data, size_t length) {
        auto it = fdToClientState.find(clientFd);
        if (it == fdToClientState.end()) {
            return;
        }
        it->second.buffer.append(data, length);
    }

    bool hasPendingOutput(int clientFd) const {
        auto it = fdToClientState.find(clientFd);
        return it != fdToClientState.end() && !it->second.outBuffer.empty();
    }

    void flushOutput(int clientFd) {
        auto it = fdToClientState.find(clientFd);
        if (it == fdToClientState.end()) {
            return;
        }
        ClientState& state = it->second;
        if (state.outBuffer.empty()) {
            return;
        }

        ssize_t sent = send(clientFd, state.outBuffer.data(), state.outBuffer.size(), MSG_DONTWAIT);
        if (sent < 0) {
            return;
        }
        state.outBuffer.erase(0, static_cast<size_t>(sent));
    }

    void markActive(int clientFd) {
        activeFds.push_back(clientFd);
    }

    void clearActiveFds() {
        activeFds.clear();
    }

    const std::vector<int>& getActiveFds() const {
        return activeFds;
    }

    std::vector<int> processBuffers() {
        std::vector<int> quittingClients;
        std::vector<int> toProcess = activeFds;

        for (int clientFd : toProcess) {
            auto it = fdToClientState.find(clientFd);
            if (it == fdToClientState.end()) {
                continue;
            }
            std::string& buffer = it->second.buffer;

            while (true) {
                size_t msgEnd = buffer.find('\n');
                if (msgEnd == std::string::npos) {
                    break;
                }
                std::string message = buffer.substr(0, msgEnd);
                buffer.erase(0, msgEnd + 1);

                if (!handleMessage(clientFd, message)) {
                    continue;
                }
                if (!buffer.empty()) {
                    std::cout << "Discarding incomplete buffer for client "
                              << clientFd << ": " << buffer << std::endl;
                    buffer.clear();
                }
                quittingClients.push_back(clientFd);
                break;
            }
        }

        for (int clientFd : quittingClients) {
            removeClient(clientFd);
        }
        return quittingClients;
    }
};

const char* DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;
const int MAX_CLIENTS = 4096;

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

    Server server;
    std::unordered_set<int> clientFds;
    std::unordered_set<int> writeRegisteredFds;
    std::vector<struct kevent> eventList(1024);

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

        server.clearActiveFds();

        for (int n = 0; n < ready; ++n) {
            int fd = static_cast<int>(eventList[n].ident);
            if (eventList[n].filter == EVFILT_WRITE) {
                server.flushOutput(fd);
                server.markActive(fd);
                continue;
            }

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
                server.addClient(clientFd);
                continue;
            }

            //existing client
            int clientFd = fd;
            char buffer[1024];
            ssize_t bytes = recv(clientFd, buffer, sizeof(buffer), 0);

            //disconnected client
            if (bytes <= 0) {
                //error -- still proceed to disconnect
                if (bytes < 0) {
                    perror("recv");
                }
                std::cout << "Client disconnected (fd "
                          << clientFd << ")\n";

                server.removeClient(clientFd);
                close(clientFd);
                clientFds.erase(clientFd);
                writeRegisteredFds.erase(clientFd);
                continue;
            }
            std::cout << "recv() on fd " << clientFd << ": " << bytes << " bytes: [" << std::string(buffer, bytes) << "]\n";

            server.appendData(clientFd, buffer, static_cast<size_t>(bytes));
            server.markActive(clientFd);
        }

        for (int clientFd : server.processBuffers()) {
            std::cout << "Client quit (fd " << clientFd << ")\n";
            shutdown(clientFd, SHUT_RDWR);
            close(clientFd);
            clientFds.erase(clientFd);
            writeRegisteredFds.erase(clientFd);
        }

        for (int clientFd : server.getActiveFds()) {
            if (clientFds.count(clientFd) == 0) {
                continue; //already closed this
            }
            bool pending = server.hasPendingOutput(clientFd);
            bool registered = writeRegisteredFds.count(clientFd) > 0;
            if (pending == registered) {
                continue;
            }

            struct kevent writeChange{};
            EV_SET(&writeChange, clientFd, EVFILT_WRITE,
                   pending ? EV_ADD : EV_DELETE, 0, 0, nullptr);
            if (kevent(kq, &writeChange, 1, nullptr, 0, nullptr) < 0) {
                perror("kevent (write filter)");
                continue;
            }
            if (pending) {
                writeRegisteredFds.insert(clientFd);
            } else {
                writeRegisteredFds.erase(clientFd);
            }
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