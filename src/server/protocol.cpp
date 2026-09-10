#include "protocol.h"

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

std::string toString(Ticker ticker) {
    switch (ticker) {
        case Ticker::JNST: return "JNST";
        case Ticker::IMCT: return "IMCT";
        default: return "UNKNOWN";
    }
}

std::string formatFill(Ticker ticker, int quantity, int price) {
    return toString(ticker) + " " + std::to_string(quantity) + " " + std::to_string(price);
}
