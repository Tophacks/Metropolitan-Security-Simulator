// SPDX-License-Identifier: Apache-2.0
// Engagements: many people act at once on real ground. Every tenth of a second is checked, as in the picture: nobody stands in
// somebody else or in a wall, nobody jumps, everything comes to an end, and what happened stays with those it happened to.
#include "Combat/Engine.h"
#include "Combat/View.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

using namespace metro;
using combat::Actor;
using combat::Engagement;
using combat::Force;
using combat::Side;
using combat::State;

namespace {

std::atomic<int> failures = 0, checks = 0;
std::string dataFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, failures < 30 ? std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond) : 0;             \
    } while (0)

std::string slurp(const std::string& name) {
    std::ifstream f(dataFolder + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Simulation city(uint64_t seed) {
    Scenario s;
    CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
    CHECK(attachMap(slurp("maps/town12.json"), s).empty());
    Simulation sim;
    CHECK(sim.create(s, seed).empty());
    return sim;
}
constexpr int kWords = 5; ///< the scenario in which they talk first
Command stage(int kind, int officers, int opponents, int others, int seed) {
    Command c;
    c.type = CommandType::StageEngagement;
    c.a = kind, c.b = officers + 100 * opponents + 10000 * others, c.c = seed;
    return c;
}
/// The same work for several numbers at once.
void together(int count, const std::function<void(int)>& f) {
    std::atomic<int> next = 0;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (int i; (i = next++) < count;) f(i);
        });
    for (auto& x : all) x.join();
}

/// Runs a staged one to its end and looks at every step.
struct Seen {
    std::set<int> states, forms, forces, tasks;
    int apart = 0, pairs = 0, upstairs = 0, indoors = 0, outdoors = 0, crossings = 0, exchanges = 0;
    double seconds = 0;
};
Seen watch(const Simulation& s, Engagement& e) {
    Seen r;
    const combat::Ground& g = s.engagementGround(e);
    std::map<int, bool> within;
    std::set<int> fired;
    while (!e.over && e.tick < 12000) {
        const std::vector<Actor> was = e.actors;
        combat::Engine(e, g).tick();
        for (size_t i = 0; i < e.actors.size(); ++i) {
            const Actor& a = e.actors[i];
            if (a.gone) continue;
            r.states.insert(static_cast<int>(a.state)), r.forces.insert(static_cast<int>(a.force));
            CHECK(std::isfinite(a.at.x) && std::isfinite(a.at.y) && a.health >= 0 && a.health <= 1 && a.stamina >= 0);
            CHECK(a.loaded >= 0 && a.spare >= 0 && a.charges >= 0);
            if (i < was.size()) {
                const Actor& b = was[i];
                CHECK(std::hypot(a.at.x - b.at.x, a.at.y - b.at.y) < 0.65); // no faster than somebody can run
                CHECK(a.at.level == b.at.level || a.stair >= 0 || b.stair >= 0);
                CHECK(a.health <= b.health + 1e-9 || a.aided);
                CHECK(a.loaded + 12 * a.spare <= b.loaded + 12 * b.spare); // nothing out of nowhere
                CHECK(!b.restrained || a.fired == b.fired);
                CHECK(!b.down || a.fired == b.fired);
                CHECK(b.loaded > 0 || a.fired == b.fired);
                if (a.fired > b.fired) fired.insert(static_cast<int>(a.side));
            }
            const bool in = a.at.level != 0 || g.inside(a.at);
            r.upstairs += a.at.level != 0, r.indoors += in, r.outdoors += !in;
            if (const auto w = within.find(a.id); w != within.end() && w->second != in) ++r.crossings;
            within[a.id] = in;
            if (a.stair < 0) CHECK(g.clear(a.at, combat::kBody - 0.01));
            for (size_t k = 0; k < i; ++k) {
                const Actor& o = e.actors[k];
                if (o.gone || o.at.level != a.at.level || (a.stair >= 0) != (o.stair >= 0)) continue;
                CHECK(std::hypot(a.at.x - o.at.x, a.at.y - o.at.y) > 2 * combat::kBody - 0.03);
                if (e.tick % 10 || a.group < 0 || a.group != o.group) continue;
                const double u = std::hypot(a.vx, a.vy), v = std::hypot(o.vx, o.vy);
                if (std::max(u, v) < 0.3) continue;
                ++r.pairs, r.apart += std::hypot(a.vx - o.vx, a.vy - o.vy) > 0.2;
            }
        }
        for (const auto& b : e.groups) r.forms.insert(static_cast<int>(b.formation)), r.tasks.insert(static_cast<int>(b.task));
    }
    r.exchanges = sizeOf(fired) > 1, r.seconds = static_cast<double>(e.tick) / combat::kTicks;
    CHECK(e.over && e.ending != combat::Ending::None);
    return r;
}

/// Every kind of place, with nobody in a wall, in somebody else or suddenly elsewhere, and everybody on their own.
void movement() {
    Seen all;
    std::map<std::string, int> endings;
    std::mutex sums;
    double longest = 0;
    int fights = 0;
    together(30, [&](int i) {
        Simulation s = city(1);
        s.advance(1);
        CHECK(s.apply(stage(i % 6, 8, 6, 4, 1 + i / 6)).empty());
        Engagement e = s.w.engagements.list.back();
        CHECK(e.actors.size() > 12);
        const Seen r = watch(s, e);
        const std::lock_guard<std::mutex> lock(sums);
        all.states.insert(r.states.begin(), r.states.end()), all.forms.insert(r.forms.begin(), r.forms.end());
        all.forces.insert(r.forces.begin(), r.forces.end()), all.tasks.insert(r.tasks.begin(), r.tasks.end());
        all.apart += r.apart, all.pairs += r.pairs, all.upstairs += r.upstairs, all.indoors += r.indoors;
        all.outdoors += r.outdoors, all.crossings += r.crossings, all.exchanges += r.exchanges;
        ++endings[combat::kEndingNames[static_cast<int>(e.ending)]], longest = std::max(longest, r.seconds);
        fights += r.exchanges && r.seconds > 45;
    });
    for (const auto& [what, n] : endings) std::printf("  %s %d,", what.c_str(), n);
    std::printf(" longest %.0f s, %d sustained exchanges, %d%% of steps apart from a colleague, %d doorways used\n", longest,
                fights, 100 * all.apart / std::max(1, all.pairs), all.crossings);
    for (int i = 0; i < static_cast<int>(State::Count); ++i)
        if (!all.states.count(i)) std::printf("  never: %s\n", combat::kStateNames[i]);
    CHECK(sizeOf(all.states) >= static_cast<int>(State::Count) - 1);
    CHECK(sizeOf(all.forms) == static_cast<int>(combat::Formation::Count));
    CHECK(sizeOf(all.forces) == static_cast<int>(Force::Count));
    CHECK(sizeOf(all.tasks) >= static_cast<int>(combat::Task::Count) - 2);
    CHECK(endings.size() >= 3 && longest <= 1030 && fights >= 8);
    CHECK(all.apart > all.pairs / 2); // a group does not move as one body
    CHECK(all.upstairs > 0 && all.indoors > 0 && all.outdoors > 0 && all.crossings > 20);
}

/// Somebody who has a weapon and does nothing with it is hardly ever shot at, and lethal force always follows from a belief.
void force() {
    int calm = 0, shotAt = 0, wrong = 0, lethal = 0, lesser = 0;
    std::mutex sums;
    together(40, [&](int i) {
        Simulation s = city(1);
        s.advance(1);
        const bool peaceful = i % 2 == 0;
        CHECK(s.apply(stage(peaceful ? kWords : i / 2 % 2, 6, 4, 2, 100 + i)).empty());
        Engagement e = s.w.engagements.list.back();
        if (peaceful)
            for (Actor& a : e.actors)
                if (a.side == Side::Opponents)
                    a.firearm = true, a.loaded = 12, a.drawn = a.wanted = combat::Tool::None, a.aggression = 0;
        const combat::Ground& g = s.engagementGround(e);
        while (!e.over && e.tick < 12000) combat::Engine(e, g).tick();
        const std::lock_guard<std::mutex> lock(sums);
        bool shot = false;
        for (const auto& r : e.records) {
            const Actor &a = at(e.actors, r.who), &t = at(e.actors, r.target);
            CHECK(r.level != Force::None && r.t <= r.last && r.last <= e.tick);
            if (a.side != Side::Officers) continue;
            if (r.level == Force::LessLethal || r.level == Force::Physical) ++lesser;
            if (r.level != Force::Lethal) continue;
            ++lethal, wrong += r.disproportionate, shot |= t.side == Side::Opponents;
            if (r.outcome != "struck in place of another") CHECK(r.believed > 0.44); // the least that anybody acts upon
        }
        if (peaceful) ++calm, shotAt += shot;
    });
    std::printf(
        "  %d of %d calm people's groups with weapons were fired at; %d uses of lethal force, %d of them wrong; %d lesser\n",
        shotAt, calm, lethal, wrong, lesser);
    CHECK(shotAt <= calm / 5);
    CHECK(lethal > 20 && wrong > 0 && wrong < lethal && lesser > 5);
}

/// A save in the middle goes on exactly as if nothing had happened, and the command log leads to the same city.
void saves() {
    together(6, [&](int i) {
        Simulation s = city(3);
        s.advance(60);
        CHECK(s.apply(stage(i, 7, 5, 3, 11 + i)).empty());
        CHECK(s.apply(stage((i + 3) % 6, 4, 4, 0, 40 + i)).empty()); // two at the same time
        for (const int part : {7, 13, 40}) {
            s.advance(part);
            Simulation t;
            const std::string text = s.save();
            CHECK(t.load(text).empty());
            CHECK(t.save() == text);
            for (int k = 0; k < 25; ++k) s.advance(1);
            t.advance(25);
            CHECK(t.save() == s.save());
            const int id = sizeOf(s.w.engagements.list) - 1;
            CHECK(engagementJson(s, id, true) == engagementJson(t, id, true));
        }
        s.advance(1100);
        for (const Engagement& e : s.w.engagements.list) CHECK(e.over); // nothing goes on for ever
        Simulation again = city(3);
        again.advance(60);
        for (const Command& c : s.w.commands) CHECK(again.apply(c).empty());
        again.advance(s.w.now - again.w.now);
        CHECK(again.save() == s.save());
    });
    // Orders that make no sense are refused and change nothing.
    Simulation s = city(3);
    const std::string before = s.save();
    for (const Command& c : {stage(7, 4, 4, 0, 1), stage(6, 17, 4, 0, 1), stage(6, 4, 4, 11, 1), stage(-1, 4, 4, 0, 1),
                             stage(0, 0, 4, 0, 1), stage(0, 4, 17, 0, 1), stage(0, 4, 4, 13, 1)})
        CHECK(!s.apply(c).empty());
    CHECK(s.save() == before);
}

/// In the city they begin by themselves, with the people who are there, and everybody goes on from where they stand.
void natural() {
    int begun = 0, officers = 0, passers = 0, left = 0;
    std::map<std::string, int> endings;
    std::mutex sums;
    together(3, [&](int i) {
        Simulation s = city(3 + static_cast<uint64_t>(i));
        for (auto& p : s.w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4; // a rougher city, to see more
        CHECK(!s.w.engagements.enabled); // a city does not do this unless it is asked to
        s.w.engagements.enabled = true;
        const World& w = s.w;
        std::map<int64_t, std::pair<double, double>> place;
        std::map<Id, SimTime> over;
        const auto spot = [&](int64_t key, double& x, double& y) {
            const Body& b =
                key % 4 == 2 ? at(w.people, static_cast<Id>(key / 4)).body : at(w.civilians, static_cast<Id>(key / 4)).body;
            double h;
            if (b.at.kind != PlaceKind::Point) return false;
            if (key % 4 == 1) // on their way again in a vehicle
                if (const Id m = at(w.civilians, static_cast<Id>(key / 4)).mover;
                    m != kNone && at(w.movers, m).mode != TravelMode::Walk)
                    return false;
            s.bodyPosition(b, x, y, h);
            return true;
        };
        while (w.now < 14 * kDay) {
            const Engagement* live = nullptr;
            for (const Engagement& e : w.engagements.list)
                if (!e.over || w.now - over[e.id] < 60) live = &e;
            if (!live) place.clear();
            s.advance(live ? 1 : 20);
            for (const Engagement& e : w.engagements.list) {
                if (e.over && !over.count(e.id)) over[e.id] = w.now;
                if (e.over && w.now - over[e.id] >= 60) continue;
                for (const Actor& a : e.actors) {
                    double x, y;
                    if (a.key < 0 || !spot(a.key, x, y)) {
                        place.erase(a.key);
                        continue;
                    }
                    if (const auto p = place.find(a.key); p != place.end())
                        CHECK(std::hypot(x - p->second.first, y - p->second.second) < 7);
                    place[a.key] = {x, y};
                }
            }
        }
        const std::lock_guard<std::mutex> lock(sums);
        for (const Engagement& e : w.engagements.list) {
            ++begun, ++endings[combat::kEndingNames[static_cast<int>(e.ending)]];
            CHECK(e.contact != kNone && !e.staged);
            for (const Actor& a : e.actors) {
                CHECK(a.key >= 0); // nobody is made up for it
                officers += a.side == Side::Officers, passers += a.side == Side::Bystanders;
                if (a.side == Side::Officers && a.down) CHECK(at(w.people, static_cast<Id>(a.key / 4)).body.health < 1 || e.over);
            }
            if (e.over && w.now - over[e.id] > 6 * kHour) left += at(w.society.contacts, e.contact).stage != ContactStage::Over;
            if (e.over)
                for (const auto& r : e.records)
                    if (r.level == Force::Lethal && at(e.actors, r.who).side == Side::Officers)
                        CHECK(std::any_of(w.society.decisions.begin(), w.society.decisions.end(),
                                          [&](const Decision& d) { return d.contact == e.contact && d.review; }));
        }
    });
    for (const auto& [what, n] : endings) std::printf("  %s %d,", what.c_str(), n);
    std::printf(" %d began, %d officers, %d passers-by, %d contacts still open\n", begun, officers, passers, left);
    CHECK(begun >= 3 && officers >= begun && left == 0);
    // Cities without laws of their own keep the rules they had.
    Scenario plain;
    CHECK(loadScenario(slurp("prototype_district.json"), slurp("incident_types.json"), plain).empty());
    Simulation old;
    CHECK(old.create(plain, 1).empty());
    CHECK(!old.w.engagements.enabled && old.save().find("\"engagements\"") == std::string::npos);
}

/// What it costs. The city must be able to go on around it.
void cost() {
    Simulation s = city(1);
    s.advance(1);
    double sum = 0, worst = 0;
    int steps = 0;
    size_t people = 0, bytes = 0;
    for (int kind = 0; kind < 6; ++kind) {
        CHECK(s.apply(stage(kind, 16, 16, 12, 5)).empty());
        Engagement e = s.w.engagements.list.back();
        const combat::Ground& g = s.engagementGround(e);
        for (int second = 0; second < 90 && !e.over; ++second) {
            const auto t = std::chrono::steady_clock::now();
            for (int i = 0; i < combat::kTicks; ++i) combat::Engine(e, g).tick();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
            sum += ms, worst = std::max(worst, ms), ++steps, people = std::max(people, e.actors.size());
        }
        bytes = std::max(bytes, engagementsJson(s, e.x, e.y, 400, false).size());
        s.advance(1100);
    }
    std::printf("  %zu people: %.2f ms for a simulated second on average, %.1f ms at worst; a view has %zu kB\n", people,
                sum / steps, worst, bytes / 1024);
    CHECK(sum / steps < 100); // a tenth of real time, also on a slow machine
}

/// Two groups of residents that are told to meet: as many as asked for, seen through by the city's own rules, and it ends.
void clash() {
    std::map<std::string, int> ends;
    int policed = 0, shots = 0, hurt = 0, seconds = 0, contacts = 0, known = 0, close = 0, pairs = 0;
    SimTime longest = 0;
    bool saved = false;
    const int sizes[][3] = {{3, 3, 3}, {8, 6, 5}, {16, 16, 5}, {1, 4, 0}, {12, 5, 8}};
    for (int seed = 1; seed <= 5; ++seed) {
        Simulation s = city(static_cast<uint64_t>(seed));
        s.advance(17 * kHour);
        World& w = s.w;
        const auto& size = sizes[seed - 1];
        Command c = stage(6, size[0], size[1], size[2], seed);
        const size_t before = w.society.clashes.size();
        CHECK(!s.apply(stage(6, 17, 3, 0, 1)).empty() && !s.apply(stage(6, 3, 0, 0, 1)).empty());
        CHECK(w.society.clashes.size() == before);
        const std::string problem = s.apply(c);
        CHECK(problem.empty());
        if (!problem.empty()) {
            std::printf("  %s\n", problem.c_str());
            continue;
        }
        const Id id = w.society.clashes.back().id;
        const auto now = [&]() -> const Clash& { return w.society.clashes[static_cast<size_t>(id)]; };
        std::array<int, 2> n{};
        std::set<Id> different;
        for (const auto& f : now().fighters) {
            ++n[static_cast<size_t>(f.side)], different.insert(f.civilian);
            CHECK(s.fights(f));
        }
        CHECK(n[0] == size[0] && n[1] == size[1] && different.size() == now().fighters.size());
        const SimTime began = w.now;
        while (now().stage != ClashStage::Over && w.now - began < kHour) {
            if (!saved && now().stage == ClashStage::Open) {
                saved = true;
                Simulation t, u;
                const std::string half = s.save();
                CHECK(t.load(half).empty() && u.load(half).empty());
                for (int k = 0; k < 300; ++k) t.advance(1);
                u.advance(300);
                CHECK(t.stateHash() == u.stateHash());
            }
            s.advance(1), ++seconds;
            const auto& all = now().fighters;
            for (size_t i = 0; i < all.size(); ++i)
                for (size_t j = i + 1; j < all.size(); ++j) {
                    if (!s.fights(all[i]) || !s.fights(all[j])) continue;
                    const Place &a = w.civilians[static_cast<size_t>(all[i].civilian)].body.at,
                                &b = w.civilians[static_cast<size_t>(all[j].civilian)].body.at;
                    ++pairs, close += std::hypot(a.x - b.x, a.y - b.y) < 0.5;
                }
        }
        CHECK(now().stage == ClashStage::Over);
        while (now().incident == kNone && w.society.offences[static_cast<size_t>(now().offence)].incident == kNone &&
               w.now - began < kHour)
            s.advance(1);
        known += w.society.offences[static_cast<size_t>(now().offence)].incident != kNone;
        ++ends[now().outcome], policed += now().police > 0, hurt += now().hurtA + now().hurtB;
        longest = std::max(longest, w.now - began);
        for (const auto& d : w.society.discharges) shots += d.contact == clashKey(id);
        for (const auto& k : w.society.contacts) contacts += now().incident != kNone && k.incident == now().incident;
    }
    for (const auto& [what, n] : ends) std::printf("  %s: %d\n", what.c_str(), n);
    std::printf("  %d shots, %d hurt, police at %d, %d encounters with them, %d seconds, longest %d s, %d of %d pairs closer "
                "than 0.5 m\n",
                shots, hurt, policed, contacts, seconds, static_cast<int>(longest), close, pairs);
    CHECK(saved && shots > 0 && hurt > 0 && known == 5); // police may come too late, but they are always called
    CHECK(close * 200 < pairs);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{{"movement", movement}, {"force", force}, {"saves", saves},
                                                   {"natural", natural},   {"cost", cost},   {"clash", clash}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks.load(), failures.load());
    return failures ? 1 : 0;
}
