#ifndef ORDER_BOOK_H
#define ORDER_BOOK_H

#include <cstdint>
#include <unordered_map>
#include <list>
#include <optional>
#include <vector>

#include "common.h"

typedef std::unordered_map<int, std::list<Order>> Book;

class Orderbook {
  Book buyBook;
  Book sellBook;
  std::unordered_map<int, std::list<Order>::iterator> orderLocation;

  bool deleteOrder(int orderId);

  public:
    std::vector<Trade> addOrder(Order order);

    bool cancelOrder(int orderId, const UserId& userId);

};

#endif
