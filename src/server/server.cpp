#include "server.h"

#include <cctype>
#include <cerrno>
#include <iostream>

#include <sys/socket.h>

Server::Server() : orderbooks(Ticker::TICKER_COUNT) {}

void Server::addClient(int clientFd) {
    fdToClientState[clientFd] = ClientState{};
}

void Server::removeClient(int clientFd) {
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

void Server::appendData(int clientFd, const char* data, size_t length) {
    auto it = fdToClientState.find(clientFd);
    if (it == fdToClientState.end()) {
        return;
    }
    it->second.buffer.append(data, length);
}

bool Server::processClientBuffer(int clientFd, ClientState& state) {
    std::string& buffer = state.buffer;

    while (true) {
        size_t msgEnd = buffer.find('\n');
        if (msgEnd == std::string::npos) {
            return false;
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
        return true;
    }
}

std::vector<int> Server::processBuffers() {
    std::vector<int> quittingClients;
    std::vector<int> toProcess = activeFds;

    for (int clientFd : toProcess) {
        auto it = fdToClientState.find(clientFd);
        if (it == fdToClientState.end()) {
            continue;
        }
        if (processClientBuffer(clientFd, it->second)) {
            quittingClients.push_back(clientFd);
        }
    }

    for (int clientFd : quittingClients) {
        removeClient(clientFd);
    }
    return quittingClients;
}

bool Server::hasPendingOutput(int clientFd) const {
    auto it = fdToClientState.find(clientFd);
    return it != fdToClientState.end() && !it->second.outBuffer.empty();
}

void Server::flushOutput(int clientFd) {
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

void Server::markActive(int clientFd) {
    activeFds.push_back(clientFd);
}

void Server::clearActiveFds() {
    activeFds.clear();
}

const std::vector<int>& Server::getActiveFds() const {
    return activeFds;
}

void Server::cropOutBuffer(int clientFd, ClientState& state) {
    size_t cutoff = state.outBuffer.rfind('\n', MAX_OUT_BUFFER_BYTES - 1);
    size_t keep = (cutoff == std::string::npos) ? 0 : cutoff + 1;
    size_t droppedBytes = state.outBuffer.size() - keep;

    state.outBuffer.erase(keep);
    std::cout << "Client " << clientFd << " is slow: dropped " << droppedBytes << std::endl;
}

void Server::queueSend(int clientFd, const std::string& data) {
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
                return;
            }
            sent = 0; 
        }
        state.outBuffer.append(data, static_cast<size_t>(sent), std::string::npos);
    } else {
        state.outBuffer += data;
    }

    if (state.outBuffer.size() > MAX_OUT_BUFFER_BYTES) {
        cropOutBuffer(clientFd, state);
    }
}

void Server::sendReply(int clientFd, ServerReply reply, const std::string& detail) {
    std::string line = toString(reply);
    if (!detail.empty()) {
        line += " " + detail;
    }
    line += "\n";
    queueSend(clientFd, line);
}

void Server::notifyUser(const UserId& userId, ServerReply reply, const std::string& detail) {
    auto it = usernameToFd.find(userId);
    if (it == usernameToFd.end()) {
        return;
    }
    sendReply(it->second, reply, detail);
}

bool Server::handleMessage(int clientFd, const std::string& message) {
    std::cout << "[client " << clientFd << "] " << message << std::endl;

    std::istringstream iss(message);
    auto command = parser.parseCommand(iss);
    ClientState& state = fdToClientState[clientFd];

    if (!command) {
        sendReply(clientFd, ServerReply::ERROR, "Unrecognized command");
        return false;
    }

    switch (state.role) {
        case ClientRole::UNKNOWN:     return handleUnknown(clientFd, *command, iss);
        case ClientRole::TRADER:      return handleTrader(clientFd, *command, iss);
        case ClientRole::MARKET_DATA: return handleMarketData(clientFd, *command, iss);
    }
    return false;
}

bool Server::handleUnknown(int clientFd, ClientCommand command, std::istringstream& iss) {
    switch (command) {
        case ClientCommand::LOGIN:
            login(clientFd, iss);
            return false;
        case ClientCommand::SUBSCRIBE:
            if (subscribe(clientFd, iss)) {
                fdToClientState[clientFd].role = ClientRole::MARKET_DATA;
            }
            return false;
        case ClientCommand::QUIT:
            return quit(clientFd);
        default:
            sendReply(clientFd, ServerReply::ERROR, "Must LOGIN or SUBSCRIBE first");
            return false;
    }
}

bool Server::handleTrader(int clientFd, ClientCommand command, std::istringstream& iss) {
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

bool Server::handleMarketData(int clientFd, ClientCommand command, std::istringstream& iss) {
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

bool Server::isValidUsername(const std::string& username) const {
    if (username.empty()) {
        return false;
    }
    for (char c : username) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
            return false;
        }
    }
    return usernameToFd.find(username) == usernameToFd.end();
}

bool Server::login(int clientFd, std::istringstream& iss) {
    auto username = parser.parseUsername(iss);
    if (!username || !isValidUsername(*username)) {
        sendReply(clientFd, ServerReply::ERROR, "Empty or already used username");
        return false;
    }
    ClientState& state = fdToClientState[clientFd];
    state.role = ClientRole::TRADER;
    state.username = *username;
    usernameToFd[*username] = clientFd;
    sendReply(clientFd, ServerReply::OK);
    return true;
}

bool Server::subscribe(int clientFd, std::istringstream& iss) {
    auto ticker = parser.parseTicker(iss);
    if (!ticker) {
        sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
        return false;
    }
    tickerToSubscribers[*ticker].insert(clientFd);
    sendReply(clientFd, ServerReply::OK);
    return true;
}

bool Server::unsubscribe(int clientFd, std::istringstream& iss) {
    auto ticker = parser.parseTicker(iss);
    if (!ticker) {
        sendReply(clientFd, ServerReply::ERROR, "Invalid ticker");
        return false;
    }
    tickerToSubscribers[*ticker].erase(clientFd);
    sendReply(clientFd, ServerReply::OK);
    return true;
}

bool Server::placeOrder(int clientFd, ClientCommand command, std::istringstream& iss) {
    ClientState& state = fdToClientState[clientFd];
    if (state.role != ClientRole::TRADER) {
        sendReply(clientFd, ServerReply::ERROR, "Must be a trader");
        return false;
    }

    auto request = parser.parseOrderRequest(iss);
    if (!request) {
        sendReply(clientFd, ServerReply::ERROR, "Invalid order request");
        return false;
    }

    Order order(
        command == ClientCommand::BUY ? Side::BUY : Side::SELL,
        state.username,
        nextOrderId++,
        request->price,
        request->quantity
    );
    sendReply(clientFd, ServerReply::ORDER_ACCEPTED, std::to_string(order.orderId));

    std::vector<Trade> trades = orderbooks[request->ticker].addOrder(order);

    int filled = totalQuantity(trades);
    if (filled > 0) {
        notifyOrderOwner(order, request->ticker, trades);
        notifyCounterparties(order, request->ticker, trades);
        broadcastTrade(request->ticker, filled, order.price);
    }
    return true;
}

bool Server::cancelOrder(int clientFd, std::istringstream& iss) {
    auto orderIdOpt = parser.parseOrderId(iss);
    if (!orderIdOpt) {
        sendReply(clientFd, ServerReply::ERROR, "Invalid order ID");
        return false;
    }
    int orderId = *orderIdOpt;
    const UserId& userId = fdToClientState[clientFd].username;

    for (auto& orderbook : orderbooks) {
        if (orderbook.cancelOrder(orderId, userId)) {
            sendReply(clientFd, ServerReply::ORDER_CANCELLED, std::to_string(orderId));
            return true;
        }
    }

    sendReply(clientFd, ServerReply::ERROR, "No such open order for this trader");
    return false;
}

bool Server::quit(int clientFd) {
    sendReply(clientFd, ServerReply::OK);
    return true;
}

int Server::totalQuantity(const std::vector<Trade>& trades) {
    int total = 0;
    for (const Trade& trade : trades) {
        total += trade.quantity;
    }
    return total;
}

void Server::notifyOrderOwner(const Order& order, Ticker ticker, const std::vector<Trade>& trades) {
    ServerReply reply = (order.side == Side::BUY) ? ServerReply::BOUGHT : ServerReply::SOLD;
    notifyUser(order.userId, reply, formatFill(ticker, totalQuantity(trades), order.price));
}

void Server::notifyCounterparties(const Order& order, Ticker ticker, const std::vector<Trade>& trades) {
    for (const Trade& trade : trades) {
        if (trade.quantity <= 0) continue;
        std::string detail = formatFill(ticker, trade.quantity, trade.price);
        if (order.side == Side::BUY) {
            notifyUser(trade.seller, ServerReply::SOLD, detail);
        } else {
            notifyUser(trade.buyer, ServerReply::BOUGHT, detail);
        }
    }
}

void Server::broadcastTrade(Ticker ticker, int quantity, int price) {
    for (int subscriberFd : tickerToSubscribers[ticker]) {
        sendReply(subscriberFd, ServerReply::TRADE, formatFill(ticker, quantity, price));
    }
}
