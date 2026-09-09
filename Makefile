CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pedantic

# Source files
SERVER_SRC = server/exchange_server.cpp server/parser.cpp server/order_book.cpp
TRADER_SRC = client/trader.cpp
MARKET_DATA_SRC = client/market_data.cpp
BONUS_SRC = client/bonus.cpp

# Executable paths
SERVER_BIN = server/run-server
TRADER_BIN = client/run-trader
MARKET_DATA_BIN = client/run-market-data
BONUS_BIN = client/run-bonus

.PHONY: all server trader market-data bonus clean

all: server trader market-data bonus

server: $(SERVER_BIN)

$(SERVER_BIN): $(SERVER_SRC)
	$(CXX) $(CXXFLAGS) $(SERVER_SRC) -o $(SERVER_BIN)

trader: $(TRADER_BIN)

$(TRADER_BIN): $(TRADER_SRC)
	$(CXX) $(CXXFLAGS) $(TRADER_SRC) -o $(TRADER_BIN)

market-data: $(MARKET_DATA_BIN)

$(MARKET_DATA_BIN): $(MARKET_DATA_SRC)
	$(CXX) $(CXXFLAGS) $(MARKET_DATA_SRC) -o $(MARKET_DATA_BIN)

bonus: $(BONUS_BIN)

$(BONUS_BIN): $(BONUS_SRC)
	$(CXX) $(CXXFLAGS) $(BONUS_SRC) -o $(BONUS_BIN)

clean:
	rm -f $(SERVER_BIN) $(TRADER_BIN) $(MARKET_DATA_BIN) $(BONUS_BIN)