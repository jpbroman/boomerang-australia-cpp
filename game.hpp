#pragma once

#include <functional>
#include <iosfwd>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace boomerang {

// A null answer sends an update. Returning false hands control to a bot.
using Exchange = std::function<bool(std::string_view, std::string*)>;

void play(int bots, const std::vector<Exchange>& humans, std::ostream& log,
          std::mt19937& random);
std::string trim(std::string_view input);
int number(std::string_view input);

} // namespace boomerang
