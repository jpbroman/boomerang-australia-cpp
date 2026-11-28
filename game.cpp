#include "game.hpp"
#include "deck.hpp"

#include <algorithm>
#include <bitset>
#include <charconv>
#include <cctype>
#include <cstdlib>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace boomerang {

std::string trim(std::string_view input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == input.npos) {
        return {};
    }
    return std::string(input.substr(first, input.find_last_not_of(" \t\r\n") - first + 1));
}

int number(std::string_view input) {
    auto value = trim(input);
    if (value.starts_with('+')) {
        value.erase(0, 1);
    }
    if (value.empty() || !std::isdigit(static_cast<unsigned char>(value.front()))) {
        return -1;
    }
    int result = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end ? result : -1;
}

namespace {

using Cards = std::vector<int>;
using Points = std::array<int, 6>;
inline constexpr std::array categories{
    "Throw and catch", "Tourist sites", "Collections", "Animals", "Activities", "Region bonus"
};
inline constexpr std::array activityPoints{0, 0, 2, 4, 7, 10, 15};

struct Player {
    Exchange exchange;
    bool replaced{};
    Cards hand;
    Cards draft;
    std::bitset<deck.size()> visited;
    std::bitset<regions.size()> completed;
    std::bitset<activities.size()> used;
    Points totals{};
};

int total(const Points& points) {
    return std::accumulate(points.begin(), points.end(), 0);
}

std::string playerName(int id) {
    return "Player " + std::to_string(id);
}

void showCards(std::ostream& out, const Cards& cards, std::size_t start = 0) {
    for (auto i = start; i < cards.size(); ++i) {
        const auto& c = deck[cards[i]];
        out << "  [" << c.site << "] " << c.name << " (" << c.number << "), "
            << regions[c.region] << " | " << collections[c.collection] << " | "
            << animals[c.animal] << " | " << activities[c.activity] << '\n';
    }
}

// A null answer marks a plain update rather than a question.
Prompt makeUpdate(std::string_view text) {
    Prompt update;
    update.mode = PromptMode::Text;
    update.title = std::string(text);
    return update;
}

bool contact(Player& player, const Prompt& prompt, std::string* answer = nullptr) {
    if (player.exchange && !player.exchange(prompt, answer)) {
        player.exchange = {};
        player.replaced = true;
    }
    return static_cast<bool>(player.exchange);
}

void publish(std::vector<Player>& players, std::ostream& log, std::string_view message) {
    for (std::size_t i = 0; i < players.size(); ++i) {
        if (std::exchange(players[i].replaced, false)) {
            const auto notice = playerName(i) + " disconnected. A bot takes over.\n";
            log << notice;
            for (auto& player : players) {
                contact(player, makeUpdate(notice));
            }
        }
    }
    const Prompt update = makeUpdate(message);
    for (auto& player : players) {
        contact(player, update);
    }
}

void draftCard(Player& player, bool isThrow, std::mt19937& random) {
    Prompt prompt;
    prompt.mode = PromptMode::Cards;
    prompt.allowText = true;
    prompt.title = isThrow ? "Choose your hidden Throw card." : "Choose a card to draft.";
    for (const int card : player.hand) {
        const auto& chosen = deck[card];
        Choice choice;
        choice.id = std::string(1, chosen.site);
        choice.label = chosen.name;
        choice.attributes = {
            {"Number", std::to_string(chosen.number)},
            {"Region", std::string(regions[chosen.region])},
            {"Collection", std::string(collections[chosen.collection])},
            {"Animal", std::string(animals[chosen.animal])},
            {"Activity", std::string(activities[chosen.activity])},
        };
        prompt.choices.push_back(std::move(choice));
    }
    std::string answer;
    auto chosen = player.hand.end();
    while (contact(player, prompt, &answer)) {
        answer = trim(answer);
        if (answer.size() == 1) {
            const int site = std::toupper(static_cast<unsigned char>(answer.front()));
            chosen = std::find_if(player.hand.begin(), player.hand.end(),
                                  [site](int card) { return deck[card].site == site; });
            if (chosen != player.hand.end()) {
                break;
            }
        }
    }
    if (chosen == player.hand.end()) {
        std::uniform_int_distribution<std::size_t> pick(0, player.hand.size() - 1);
        chosen = player.hand.begin() + pick(random);
    }
    player.draft.push_back(*chosen);
    player.hand.erase(chosen);
}

int scoreActivity(Player& player, const std::vector<std::pair<int, int>>& options) {
    if (options.empty()) {
        return 0;
    }
    const auto best = std::max_element(options.begin(), options.end(),
        [](auto a, auto b) { return a.second < b.second; });
    int choice = best->second > 0 ? static_cast<int>(best - options.begin()) + 1 : 0;
    Prompt prompt;
    prompt.mode = PromptMode::Buttons;
    prompt.allowText = true;
    prompt.title = "Choose one activity to score. Each activity can be scored once per game.";
    prompt.choices.push_back({"0", "Skip", {}});
    for (std::size_t i = 0; i < options.size(); ++i) {
        const auto [activity, points] = options[i];
        prompt.choices.push_back({std::to_string(i + 1),
                                  std::string(activities[activity]) + ", " +
                                      std::to_string(points) + " points",
                                  {}});
    }
    std::string answer;
    while (contact(player, prompt, &answer)) {
        const int parsed = number(answer);
        if (parsed >= 0 && parsed <= static_cast<int>(options.size())) {
            choice = parsed;
            break;
        }
    }
    if (choice == 0) {
        return 0;
    }
    const auto [activity, points] = options[choice - 1];
    player.used.set(activity);
    return points;
}

Points score(Player& player) {
    Points points{};
    points[0] = std::abs(deck[player.draft.front()].number - deck[player.draft.back()].number);
    std::array<int, animals.size()> animalCounts{};
    std::array<int, activities.size()> activityCounts{};
    std::vector<int> activityOrder;
    for (const auto id : player.draft) {
        const auto& card = deck[id];
        points[1] += !player.visited.test(id);
        player.visited.set(id);
        points[2] += collectionPoints[card.collection];
        ++animalCounts[card.animal];
        if (activityCounts[card.activity]++ == 0 && card.activity != 0) {
            activityOrder.push_back(card.activity);
        }
    }
    if (points[2] <= 7) {
        points[2] *= 2;
    }
    for (std::size_t a = 1; a < animalCounts.size(); ++a) {
        points[3] += (animalCounts[a] / 2) * pairPoints[a];
    }
    std::vector<std::pair<int, int>> options;
    for (int activity : activityOrder) {
        if (!player.used.test(activity)) {
            options.emplace_back(activity, activityPoints[std::min(activityCounts[activity], 6)]);
        }
    }
    points[4] = scoreActivity(player, options);
    return points;
}

void scoreRound(std::vector<Player>& players, std::bitset<regions.size()>& claimed,
                int round, std::ostream& log) {
    auto claimedThisRound = claimed;
    std::ostringstream results;
    results << "\nScores for round " << round << ":\n";
    for (std::size_t i = 0; i < players.size(); ++i) {
        auto& player = players[i];
        auto points = score(player);
        std::vector<std::string_view> completed;
        for (std::size_t region = 0; region < regions.size(); ++region) {
            if (player.completed.test(region)) {
                continue;
            }
            bool allVisited = true;
            for (std::size_t id = 0; id < deck.size(); ++id) {
                if (deck[id].region == static_cast<int>(region) && !player.visited.test(id)) {
                    allVisited = false;
                    break;
                }
            }
            if (allVisited) {
                player.completed.set(region);
                completed.push_back(regions[region]);
                claimedThisRound.set(region);
                if (!claimed.test(region)) {
                    points[5] += 3;
                }
            }
        }
        results << playerName(i) << " drafted:\n";
        showCards(results, player.draft);
        for (std::size_t j = 0; j < points.size(); ++j) {
            player.totals[j] += points[j];
            results << "  " << categories[j] << ": " << points[j] << '\n';
        }
        results << "  Round total: " << total(points) << '\n';
        for (const auto region : completed) {
            results << "  Completed region: " << region << '\n';
        }
    }
    claimed = claimedThisRound;
    log << results.str();
    publish(players, log, results.str());
}

void finish(std::vector<Player>& players, std::ostream& log) {
    std::vector<int> order(players.size());
    std::iota(order.begin(), order.end(), 0);
    auto rankingKey = [&players](int id) {
        const auto& points = players[id].totals;
        return std::pair{total(points), points[0]};
    };
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return rankingKey(a) > rankingKey(b); });
    std::ostringstream output;
    output << "\n================ Final scores ================\n";
    std::string winners;
    std::size_t rank = 1;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const int id = order[i];
        if (i > 0 && rankingKey(id) != rankingKey(order[i - 1])) {
            rank = i + 1;
        }
        if (rank == 1) {
            if (!winners.empty()) {
                winners += " and ";
            }
            winners += playerName(id);
        }
        output << rank << ". " << playerName(id) << ": " << total(players[id].totals) << " points\n";
        for (std::size_t j = 0; j < categories.size(); ++j) {
            output << "     " << categories[j] << ": " << players[id].totals[j] << '\n';
        }
    }
    output << "\nThe winner is " << winners << "!\n";
    log << output.str();
    publish(players, log, output.str());
}

} // namespace

void play(int bots, const std::vector<Exchange>& humans, std::ostream& log, std::mt19937& random) {
    if (bots < 0 || bots > 4 || humans.size() > 4 || humans.size() + bots < 2 ||
        humans.size() + bots > 4) {
        throw std::invalid_argument("The game requires 2–4 players.");
    }
    std::vector<Player> players(humans.size() + bots);
    for (std::size_t i = 0; i < humans.size(); ++i) {
        players[i].exchange = humans[i];
    }
    const std::string start = "Boomerang Australia starts: " + std::to_string(players.size()) +
                              " players, 4 rounds.\n";
    log << start;
    publish(players, log, start);
    std::bitset<regions.size()> claimed;
    for (int round = 1; round <= 4; ++round) {
        const auto message = "\nRound " + std::to_string(round) + " started.\n";
        log << message;
        publish(players, log, message);
        std::array<int, deck.size()> shuffled{};
        std::iota(shuffled.begin(), shuffled.end(), 0);
        std::shuffle(shuffled.begin(), shuffled.end(), random);
        auto next = shuffled.begin();
        for (auto& player : players) {
            player.hand.assign(next, next + 7);
            player.draft.clear();
            next += 7;
        }
        for (auto& player : players) {
            draftCard(player, true, random);
        }
        for (int step = 1; step <= 5; ++step) {
            // Rotating hands forward passes every hand simultaneously.
            for (std::size_t i = players.size() - 1; i > 0; --i) {
                players[i].hand.swap(players[i - 1].hand);
            }
            std::ostringstream drafts;
            drafts << "\nDrafted cards after step " << step << " (Throw cards are hidden):\n";
            for (std::size_t i = 0; i < players.size(); ++i) {
                draftCard(players[i], false, random);
                drafts << playerName(i) << ":\n";
                showCards(drafts, players[i].draft, 1);
            }
            publish(players, log, drafts.str());
        }
        std::ostringstream throws;
        throws << "\nThe Throw cards are revealed:\n";
        for (std::size_t i = 0; i < players.size(); ++i) {
            players[i].draft.push_back(players[(i + 1) % players.size()].hand.front());
            throws << playerName(i) << ":\n";
            showCards(throws, {players[i].draft.front()});
        }
        publish(players, log, throws.str());
        scoreRound(players, claimed, round, log);
    }
    finish(players, log);
}

} // namespace boomerang
