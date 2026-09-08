#include <cstdint>
#include <unordered_map>
#include <list>
#include <optional>
#include <vector>

#include "common.h"

typedef std::unordered_map<std::uint32_t, std::list<Order>> Book;

class Orderbook {
  Book buyBook;
  Book sellBook;
  std::unordered_map<std::uint64_t, std::list<Order>::iterator> orderLocation;

  bool deleteOrder(std::uint64_t orderId) {
    auto it = orderLocation.find(orderId);
    if (it == orderLocation.end()) {
      return false;
    }
    std::list<Order>::iterator orderIt = it->second;
    Side side = orderIt->side;
    Book& book = (side == Side::BUY) ? buyBook : sellBook;
    std::uint32_t price = orderIt->price;
    std::list<Order> &resting = book[price];
    resting.erase(orderIt);
    if (resting.empty()) {
      book.erase(price);
    }
    orderLocation.erase(it);
    return true;
  }

  public:
    std::vector<Trade> addOrder(Order order) {
      Side side = order.side;
      Book& sameSide = (side == Side::BUY) ? buyBook : sellBook;
      Book& oppSide = (side == Side::BUY) ? sellBook : buyBook;
      auto samePrice = oppSide.find(order.price);

      std::vector<Trade> trades;

      if (samePrice != oppSide.end()) {
        std::list<Order> &resting = samePrice->second;

        while(order.quantity > 0 && resting.size() > 0) {
          Order &frontOrder = resting.front();
          UserId buyer = (side == Side::BUY) ? order.userId : frontOrder.userId;
          UserId seller = (side == Side::SELL) ? order.userId : frontOrder.userId;
          uint32_t tradeQuantity = 0;

          if (order.quantity >= frontOrder.quantity) {
            order.quantity -= frontOrder.quantity;
            tradeQuantity = frontOrder.quantity;
            orderLocation.erase(frontOrder.orderId);
            resting.pop_front();
          }
          else
          {
            frontOrder.quantity -= order.quantity;
            tradeQuantity = order.quantity;
            order.quantity = 0;
          }

          trades.emplace_back(buyer, seller, order.price, tradeQuantity);
        }

        if (resting.empty()) {
          oppSide.erase(samePrice);
        }
      }
      if (order.quantity > 0) {
        std::list<Order> &resting = sameSide[order.price];
        resting.push_back(order);
        orderLocation[order.orderId] = --resting.end();
      }

      return trades;
    }

    bool cancelOrder(std::uint64_t orderId) {
      return deleteOrder(orderId);
    }

    
};