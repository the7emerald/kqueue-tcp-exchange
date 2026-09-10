#include "parser.h"

#include <algorithm>
#include <cctype>
#include <climits>

std::optional<ClientCommand> Parser::parseCommand(std::istringstream &input) {
    std::string commandWord;
    input >> commandWord;
    if (commandWord.empty()) {
        return std::nullopt;
    }
    return parseCommand(commandWord);
}

std::optional<ClientCommand> Parser::parseCommand(const std::string& word) const {
  if (word == "LOGIN") return ClientCommand::LOGIN;
  if (word == "BUY") return ClientCommand::BUY;
  if (word == "SELL") return ClientCommand::SELL;
  if (word == "CANCEL") return ClientCommand::CANCEL;
  if (word == "SUBSCRIBE") return ClientCommand::SUBSCRIBE;
  if (word == "UNSUBSCRIBE") return ClientCommand::UNSUBSCRIBE;
  if (word == "QUIT") return ClientCommand::QUIT;
  return std::nullopt;
}

std::optional<std::string> Parser::parseUsername(std::istringstream& input) const {
  std::string username;
  input >> username;
  if (username.empty()) {
    return std::nullopt;
  }
  return username;
}

std::optional<Ticker> Parser::parseTicker(std::istringstream& input) const {
  std::string ticker;
  input >> ticker;
  if (ticker == "JNST") return Ticker::JNST;
  if (ticker == "IMCT") return Ticker::IMCT;
  return std::nullopt;
}

std::optional<int> Parser::parseInteger(const std::string& value) const {
  if (value.empty() || !std::all_of(value.begin(), value.end(), ::isdigit)) {
      return std::nullopt;
  }

  try {
    long long parsed = std::stoll(value);
    if (parsed < 0 || parsed > INT_MAX) {
      return std::nullopt;
    }
    return static_cast<int>(parsed);
  } catch (...) {
    return std::nullopt;
  }
}

std::optional<int> Parser::parsePositiveInteger(const std::string& value) const {
  auto parsed = parseInteger(value);
  if (!parsed || *parsed <= 0) {
    return std::nullopt;
  }
  return parsed;
}

std::optional<int> Parser::parseOrderId(std::istringstream &input) const {
  std::string orderIdStr;
  input >> orderIdStr;
  return parseInteger(orderIdStr);
}

std::optional<OrderRequest> Parser::parseOrderRequest(std::istringstream& input) const {
  auto ticker = parseTicker(input);

  // Wire format is <instrument> <quantity> <price>.
  std::string quantityValue;
  std::string priceValue;
  input >> quantityValue >> priceValue;

  auto quantity = parsePositiveInteger(quantityValue);
  auto price = parsePositiveInteger(priceValue);
  if (!ticker || !quantity || !price) {
    return std::nullopt;
  }

  return OrderRequest{*ticker, *quantity, *price};
}
