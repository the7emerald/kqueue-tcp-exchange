#ifndef COMMON_H
#define COMMON_H

#include <cstdint>
typedef std::string UserId;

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