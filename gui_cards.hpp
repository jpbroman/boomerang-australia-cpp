#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// Pure layout helpers shared by the GTK drawing code and its unit tests.
namespace card_layout {

constexpr double cardWidth = 168.0;
constexpr double cardHeight = 190.0;
constexpr double cardGap = 8.0;
constexpr double margin = 8.0;
constexpr double rowExtra = 16.0;

struct Hit {
    char site{};
    double x{};
    double y{};
    double width{};
    double height{};
};

// Number of cards that fit on one row at the given widget width.
inline int columnsForWidth(int width) {
    const double usable = static_cast<double>(width) - 2.0 * margin;
    if (usable <= 0.0) {
        return 1;
    }
    return std::max(1, static_cast<int>(std::floor((usable + cardGap) / (cardWidth + cardGap))));
}

inline int rowsForCount(std::size_t count, int width) {
    const int columns = columnsForWidth(width);
    return std::max<std::size_t>(1, (count + static_cast<std::size_t>(columns) - 1) /
                                        static_cast<std::size_t>(columns));
}

inline int heightForCount(std::size_t count, int width) {
    return static_cast<int>(rowExtra) +
           rowsForCount(count, width) * static_cast<int>(cardHeight + cardGap);
}

inline const Hit* hitTest(const std::vector<Hit>& hits, double x, double y) {
    for (const Hit& hit : hits) {
        if (x >= hit.x && x < hit.x + hit.width && y >= hit.y && y < hit.y + hit.height) {
            return &hit;
        }
    }
    return nullptr;
}

} // namespace card_layout
