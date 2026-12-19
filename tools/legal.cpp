#include "chinpansy/position.hpp"
#include <iostream>
#include <string>

// 外部の検証プログラムとは標準入出力でのみ接続する。1行に1局面を受け取る。
int main() {
  for (std::string line; std::getline(std::cin, line);) {
    const auto position = chinpansy::Position::from_sfen(line);
    if (!position) {
      std::cout << "error " << position.error() << '\n';
      continue;
    }
    for (const auto move : position->legal_moves()) {
      std::cout << move.usi() << ' ';
    }
    std::cout << '\n';
  }
}
