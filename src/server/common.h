#ifndef COMMON_H
#define COMMON_H

#include <string>

typedef std::string UserId;

enum Ticker
{
  JNST,
  IMCT,
  TICKER_COUNT,
};

struct OrderRequest {
    Ticker ticker;
    int quantity;
    int price;
};

enum class Side
{
  BUY,
  SELL
};

struct Order
{
  Side side;
  UserId userId;
  int orderId;
  int price;
  int quantity;

  Order(Side side, UserId userId, int orderId, int price, int quantity) : 
        side(side), userId(userId), orderId(orderId), price(price), quantity(quantity) {}     
};

struct Trade
{
  UserId buyer;
  UserId seller;
  int price;
  int quantity;

  Trade(UserId buyer, UserId seller, int price, int quantity) : 
        buyer(buyer), seller(seller), price(price), quantity(quantity) {}
};

#endif
