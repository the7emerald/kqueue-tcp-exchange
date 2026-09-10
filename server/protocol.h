#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <string>

#include "common.h"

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

std::string toString(ServerReply reply);
std::string toString(Ticker ticker);

std::string formatFill(Ticker ticker, int quantity, int price);

struct ClientState {
    ClientRole role = ClientRole::UNKNOWN;
    std::string username;
    std::string buffer;
    std::string outBuffer;
};

#endif
