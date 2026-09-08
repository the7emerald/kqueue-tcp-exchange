#ifndef COMMON_H
#define COMMON_H

#include <cstdint>

struct UserId {
  std::uint32_t user;
  explicit UserId(std::uint32_t id) : user(id) {}
  UserId() : user(0) {}
  bool operator==(const UserId &other) const { return user == other.user; }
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
  std::uint64_t orderId;
  std::uint32_t price;
  std::uint32_t quantity;
};

struct Trade
{
  UserId buyer;
  UserId seller;
  std::uint32_t price;
  std::uint32_t quantity;

  Trade(UserId buyer, UserId seller, std::uint32_t price, std::uint32_t quantity) : 
        buyer(buyer), seller(seller), price(price), quantity(quantity) {}
};

#endif