CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pedantic

# Source files
SERVER_SRC = server/exchange_server.cpp server/parser.cpp server/order_book.cpp
TRADER_SRC = client/trader.cpp
MARKET_DATA_SRC = client/market_data.cpp

# Executable paths
SERVER_BIN = server/run-server
TRADER_BIN = client/run-trader
MARKET_DATA_BIN = client/run-market-data

.PHONY: all server trader market-data clean

all: server trader market-data

server: $(SERVER_BIN)

$(SERVER_BIN): $(SERVER_SRC)
	$(CXX) $(CXXFLAGS) $(SERVER_SRC) -o $(SERVER_BIN)

trader: $(TRADER_BIN)

$(TRADER_BIN): $(TRADER_SRC)
	$(CXX) $(CXXFLAGS) $(TRADER_SRC) -o $(TRADER_BIN)

market-data: $(MARKET_DATA_BIN)

$(MARKET_DATA_BIN): $(MARKET_DATA_SRC)
	$(CXX) $(CXXFLAGS) $(MARKET_DATA_SRC) -o $(MARKET_DATA_BIN)

clean:
	rm -f $(SERVER_BIN) $(TRADER_BIN) $(MARKET_DATA_BIN)