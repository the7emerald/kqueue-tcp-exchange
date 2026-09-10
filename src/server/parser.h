#ifndef PARSER_H
#define PARSER_H

#include <optional>
#include <sstream>
#include <string>

#include "common.h"

enum class ClientCommand {
    LOGIN,
    BUY,
    SELL,
    CANCEL,
    SUBSCRIBE,
    UNSUBSCRIBE,
    QUIT,
};

class Parser {
public:
    std::optional<ClientCommand> parseCommand(std::istringstream &input);
    std::optional<std::string> parseUsername(std::istringstream &input) const;
    std::optional<Ticker> parseTicker(std::istringstream& input) const;
    std::optional<int> parseOrderId(std::istringstream &input) const;
    std::optional<OrderRequest> parseOrderRequest(std::istringstream& input) const;

private:
    std::optional<int> parsePositiveInteger(const std::string& value) const;
    std::optional<int> parseInteger(const std::string& value) const;
    std::optional<ClientCommand> parseCommand(const std::string& word) const;
};

#endif
