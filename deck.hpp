#pragma once

#include <array>
#include <string_view>

namespace boomerang {

struct Card {
    char site;
    std::string_view name;
    int region;
    int number;
    int collection;
    int animal;
    int activity;
};

inline constexpr std::array<std::string_view, 7> regions{
    "Western Australia", "Northern Territory", "Queensland", "South Australia",
    "New South Wales", "Victoria", "Tasmania"
};
inline constexpr std::array collections{"-", "Leaves", "Wildflowers", "Shells", "Souvenirs"};
inline constexpr std::array collectionPoints{0, 1, 2, 3, 5};
inline constexpr std::array animals{"-", "Kangaroos", "Emus", "Wombats", "Koalas", "Platypuses"};
inline constexpr std::array pairPoints{0, 3, 4, 5, 7, 9};
inline constexpr std::array activities{
    "-", "Bushwalking", "Indigenous Culture", "Sightseeing", "Swimming"
};

inline constexpr std::array<Card, 28> deck{{
    {'A', "The Bungle Bungles", 0, 1, 1, 0, 2},
    {'B', "The Pinnacles", 0, 1, 0, 1, 3},
    {'C', "Margaret River", 0, 1, 3, 1, 0},
    {'D', "Kalbarri National Park", 0, 1, 2, 0, 1},
    {'E', "Uluru", 1, 4, 0, 2, 2},
    {'F', "Kakadu National Park", 1, 4, 0, 3, 3},
    {'G', "Nitmiluk National Park", 1, 4, 3, 5, 0},
    {'H', "King's Canyon", 1, 4, 0, 4, 4},
    {'I', "The Great Barrier Reef", 2, 6, 2, 0, 3},
    {'J', "The Whitsundays", 2, 6, 0, 1, 2},
    {'K', "Daintree Rainforest", 2, 6, 4, 0, 1},
    {'L', "Surfers Paradise", 2, 6, 2, 0, 4},
    {'M', "Barossa Valley", 3, 3, 0, 4, 1},
    {'N', "Lake Eyre", 3, 3, 0, 2, 4},
    {'O', "Kangaroo Island", 3, 3, 0, 1, 1},
    {'P', "Mount Gambier", 3, 3, 2, 0, 3},
    {'Q', "Blue Mountains", 4, 5, 0, 3, 2},
    {'R', "Sydney Harbour", 4, 5, 0, 2, 3},
    {'S', "Bondi Beach", 4, 5, 0, 3, 4},
    {'T', "Hunter Valley", 4, 5, 0, 2, 1},
    {'U', "Melbourne", 5, 2, 0, 3, 1},
    {'V', "The MCG", 5, 2, 1, 0, 2},
    {'W', "Twelve Apostles", 5, 2, 3, 0, 4},
    {'X', "Royal Exhibition Building", 5, 2, 1, 5, 0},
    {'Y', "Salamanca Markets", 6, 7, 1, 2, 0},
    {'Z', "Mount Wellington", 6, 7, 0, 4, 3},
    {'*', "Port Arthur", 6, 7, 1, 0, 2},
    {'-', "Richmond", 6, 7, 0, 1, 4},
}};

} // namespace boomerang
