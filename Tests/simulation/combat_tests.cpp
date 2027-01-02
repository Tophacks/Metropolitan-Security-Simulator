// SPDX-License-Identifier: Apache-2.0
// The shared combat core by itself: open fields with boxes, sides without a city, police or law behind them. If this file ever
// needs anything else than Combat/Engine.h, the core has lost what makes it fit for another game.
#include "Combat/Engine.h"
#include "Core/Json.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

using namespace metro;
using namespace metro::combat;

namespace {
int failures = 0, checks = 0;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, failures < 30 ? std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond) : 0;             \
    } while (0)

auto& at(auto& v, int i) { return v.at(static_cast<size_t>(i)); }
int sizeOf(const auto& v) { return static_cast<int>(v.size()); }
std::string written(const Battle& b) {
    JsonWriter w;
    w.write(b);
    return w.out;
}

struct Game {
    Field field;
    Battle b;
    Rng rng;
    std::vector<RoleDef> roles = commonRoles();
    SimTime now = 1;
    std::vector<Event> events;
    bool second() {
        events.clear();
        step(b, roles, field, rng, now++, events);
        return !b.over() && now < 4000;
    }
};

/// Two columns of an exploration game and a pack of machines: roles, names and weapons of its own.
Game expedition(uint64_t seed, int each, int sides = 2) {
    Game g;
    g.rng = Rng{seed * 1237};
    g.roles = {{"walker", "Walker", WeaponKind::Carbine, 0.4, 0.8, 0.9, 0.5, false, false, false, 0, 6, false},
               {"tender", "Tender", WeaponKind::Sidearm, 0.2, 1.1, 0.7, 0.3, true, false, false, 1, 3, false},
               {"warden", "Warden", WeaponKind::Rifle, 0.5, 0.9, 0.8, 0.7, false, false, true, 0, 6, false}};
    for (int i = 0; i < 70; ++i) {
        Box k;
        k.x = g.rng.range(-70, 70), k.y = g.rng.range(-70, 70), k.w = g.rng.range(1.5, 6), k.d = g.rng.range(1.5, 6);
        k.high = g.rng.chance(0.5);
        g.field.boxes.push_back(k);
    }
    g.b.tuning.accuracy = 0.6;
    g.b.sides.resize(static_cast<size_t>(sides));
    for (int s = 0; s < sides; ++s) {
        const double way = 6.2831853 * s / sides;
        Side& side = at(g.b.sides, s);
        side.name = "Column " + std::to_string(s), side.objective = s ? Objective::Hold : Objective::Take;
        side.hostile = ((1u << sides) - 1) & ~(1u << s);
        for (int i = 0; i < each; ++i) {
            if (i % 5 == 0) {
                Squad q;
                q.side = s, q.start.x = 80 * std::cos(way), q.start.y = 80 * std::sin(way);
                q.reserve = s == 0 && i == 10;
                g.b.squads.push_back(q);
            }
            Spot p;
            p.x = 48 * std::cos(way) + 2 * (i % 5) - 4, p.y = 48 * std::sin(way) + 2 * (i / 5);
            for (int n = 0; !g.field.free(p) && n < 200; ++n) p.x += 0.5;
            join(g.b, g.roles, 1000 * s + i, sizeOf(g.b.squads) - 1,
                 i % 5 == 0   ? 2
                 : i % 5 == 4 ? 1
                              : 0,
                 p, g.rng.uniform(), g.rng.uniform());
        }
    }
    return g;
}

void goesItsWay() {
    std::map<int, int> winners;
    std::set<std::string> outcomes;
    long shots = 0, reloads = 0, treated = 0, moves = 0, still = 0, orders = 0, long_ = 0;
    std::set<int> postures;
    for (uint64_t seed = 1; seed <= 24; ++seed) {
        Game g = expedition(seed, 10 + static_cast<int>(seed % 3) * 5, seed % 4 ? 2 : 3);
        std::vector<Spot> before;
        bool on = true;
        while (on) {
            before.clear();
            for (const auto& f : g.b.fighters) before.push_back(f.at);
            on = g.second();
            for (size_t i = 0; i < before.size(); ++i) {
                const Combatant& f = g.b.fighters[i];
                const double went = std::hypot(f.at.x - before[i].x, f.at.y - before[i].y);
                CHECK(went < 7); // nobody jumps
                if (!f.able()) continue;
                ++(went > 0.2 ? moves : still), postures.insert(static_cast<int>(f.posture));
                CHECK(f.loaded >= 0 && f.nerve >= 0 && f.nerve <= 1);
            }
            for (const Event& v : g.events) {
                shots += v.kind == EventKind::Shot, reloads += v.kind == EventKind::Reload;
                treated += v.kind == EventKind::Stabilised, orders += v.kind == EventKind::Order;
                if (v.kind == EventKind::Shot)
                    CHECK(at(g.b.sides, at(g.b.fighters, v.who).side).hostile >> at(g.b.fighters, v.target).side & 1);
            }
        }
        CHECK(g.b.over() && !g.b.outcome.empty());
        ++winners[g.b.winner], outcomes.insert(g.b.outcome), long_ += g.b.last - g.b.first >= 60;
    }
    std::printf("core: %ld shots, %ld reloads, %ld treated, %ld orders, %ld steps, %ld still, %zu outcomes, %ld longer than a "
                "minute\n",
                shots, reloads, treated, orders, moves, still, outcomes.size(), long_);
    CHECK(shots > 1000 && reloads > 20 && treated > 5 && orders > 50 && postures.size() >= 3);
    CHECK(winners.size() >= 2 && outcomes.size() >= 2 && long_ >= 18);
    CHECK(3 * moves > still);
}

/// The same number gives the same fight, also when it is written down in between.
void savesAndRepeats() {
    Game a = expedition(5, 15), b = expedition(5, 15);
    for (int n = 0; n < 90; ++n) a.second(), b.second();
    CHECK(written(a.b) == written(b.b));
    Battle again;
    std::string error;
    Json root;
    CHECK(parseJson(written(a.b), root, error));
    JsonReader reader(root);
    reader.read(root, again);
    CHECK(reader.ok());
    b.b = again;
    for (int n = 0; n < 200; ++n) a.second(), b.second();
    CHECK(written(a.b) == written(b.b));
}

/// Whoever commands a side is heard: pressing on, holding and leaving are different fights, and a reserve waits.
void command() {
    double gained[3] = {};
    for (uint64_t seed = 1; seed <= 6; ++seed)
        for (const Will will : {Will::Press, Will::Hold, Will::Withdraw}) {
            Game g = expedition(seed, 15);
            g.b.sides[0].will = will;
            double start = 0, end = 0;
            for (const auto& f : g.b.fighters)
                if (f.side == 0) start += f.at.x / 15;
            for (int n = 0; n < 70 && g.second(); ++n)
                if (will == Will::Hold) CHECK(g.b.squads[2].order == Order::Reserve || !g.b.squads[2].reserve);
            for (const auto& f : g.b.fighters)
                if (f.side == 0) end += f.at.x / 15;
            gained[static_cast<int>(will) - 1] += start - end;
            if (will == Will::Withdraw) CHECK(ableOf(g.b, 0) == 0 || g.now < 90);
        }
    std::printf("command: metres gained when pressing %.0f, holding %.0f, leaving %.0f\n", gained[0] / 6, gained[1] / 6,
                gained[2] / 6);
    CHECK(gained[0] > gained[1] + 6 && gained[1] > gained[2]);
}
} // namespace

int main() {
    goesItsWay();
    savesAndRepeats();
    command();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
