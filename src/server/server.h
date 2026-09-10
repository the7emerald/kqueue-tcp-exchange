#ifndef SERVER_H
#define SERVER_H

#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common.h"
#include "order_book.h"
#include "parser.h"
#include "protocol.h"

class Server {
public:
    Server();

    void addClient(int clientFd);
    void removeClient(int clientFd);

    // ---- input side -------------------------------------------------------
    void appendData(int clientFd, const char* data, size_t length);
    // Handles every complete line buffered for the active fds.
    // Returns the fds of clients that sent QUIT (already removed from state).
    std::vector<int> processBuffers();

    // ---- output side ------------------------------------------------------
    bool hasPendingOutput(int clientFd) const;
    void flushOutput(int clientFd);

    // ---- activity tracking (fds touched in the current loop iteration) ----
    void markActive(int clientFd);
    void clearActiveFds();
    const std::vector<int>& getActiveFds() const;

private:
    static constexpr size_t MAX_OUT_BUFFER_BYTES = 1 * 1024 * 1024;

    Parser parser;

    std::unordered_map<int, ClientState> fdToClientState;
    std::unordered_map<UserId, int> usernameToFd;
    std::unordered_map<Ticker, std::unordered_set<int>> tickerToSubscribers;
    std::vector<Orderbook> orderbooks;
    std::vector<int> activeFds;

    int nextOrderId = 0;

    // ---- sending ----------------------------------------------------------
    void cropOutBuffer(int clientFd, ClientState& state);
    void queueSend(int clientFd, const std::string& data);
    void sendReply(int clientFd, ServerReply reply, const std::string& detail = "");
    void notifyUser(const UserId& userId, ServerReply reply, const std::string& detail);

    // ---- message dispatch -------------------------------------------------
    // All handlers return true iff the client should be disconnected (QUIT).
    bool handleMessage(int clientFd, const std::string& message);
    bool handleUnknown(int clientFd, ClientCommand command, std::istringstream& iss);
    bool handleTrader(int clientFd, ClientCommand command, std::istringstream& iss);
    bool handleMarketData(int clientFd, ClientCommand command, std::istringstream& iss);

    // ---- individual commands (return true on success) ---------------------
    bool login(int clientFd, std::istringstream& iss);
    bool subscribe(int clientFd, std::istringstream& iss);
    bool unsubscribe(int clientFd, std::istringstream& iss);
    bool placeOrder(int clientFd, ClientCommand command, std::istringstream& iss);
    bool cancelOrder(int clientFd, std::istringstream& iss);
    bool quit(int clientFd);

    // ---- order helpers ----------------------------------------------------
    bool isValidUsername(const std::string& username) const;
    void notifyOrderOwner(const Order& order, Ticker ticker, const std::vector<Trade>& trades);
    void notifyCounterparties(const Order& order, Ticker ticker, const std::vector<Trade>& trades);
    void broadcastTrade(Ticker ticker, int quantity, int price);
    static int totalQuantity(const std::vector<Trade>& trades);

    // Processes buffered lines for one client. Returns true if it quit.
    bool processClientBuffer(int clientFd, ClientState& state);
};

#endif
