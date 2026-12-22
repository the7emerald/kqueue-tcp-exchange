CXX = c++
CXXFLAGS = -std=c++17 -Wall -Wextra -pedantic

# Source files
SERVER_SRC = src/server/main.cpp src/server/event_loop.cpp src/server/server.cpp src/server/protocol.cpp src/server/parser.cpp src/server/order_book.cpp
SERVER_HDR = $(wildcard src/server/*.h)
CLIENT_COMMON_SRC = src/client/common.cpp
CLIENT_COMMON_HDR = src/client/common.h
TRADER_SRC = src/client/trader.cpp $(CLIENT_COMMON_SRC)
MARKET_DATA_SRC = src/client/market_data.cpp $(CLIENT_COMMON_SRC)
BONUS_SRC = src/client/bonus.cpp

# Executable paths
SERVER_BIN = server/exchange_server
TRADER_BIN = client/trader_client
MARKET_DATA_BIN = client/market_data_client
BONUS_BIN = client/bonus_client

.PHONY: all server trader market-data bonus clean

all: server trader market-data bonus

server: $(SERVER_BIN)

$(SERVER_BIN): $(SERVER_SRC) $(SERVER_HDR)
	@mkdir -p server
	$(CXX) $(CXXFLAGS) $(SERVER_SRC) -o $(SERVER_BIN)

trader: $(TRADER_BIN)

$(TRADER_BIN): $(TRADER_SRC) $(CLIENT_COMMON_HDR)
	@mkdir -p client
	$(CXX) $(CXXFLAGS) $(TRADER_SRC) -o $(TRADER_BIN)

market-data: $(MARKET_DATA_BIN)

$(MARKET_DATA_BIN): $(MARKET_DATA_SRC) $(CLIENT_COMMON_HDR)
	@mkdir -p client
	$(CXX) $(CXXFLAGS) $(MARKET_DATA_SRC) -o $(MARKET_DATA_BIN)

bonus: $(BONUS_BIN)

$(BONUS_BIN): $(BONUS_SRC)
	@mkdir -p client
	$(CXX) $(CXXFLAGS) $(BONUS_SRC) -o $(BONUS_BIN)

clean:
	rm -f $(SERVER_BIN) $(TRADER_BIN) $(MARKET_DATA_BIN) $(BONUS_BIN)
