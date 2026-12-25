// SPDX-License-Identifier: Apache-2.0
// metrosim: headless runner. `metrosim help` lists the commands.
#include "World/View.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

using namespace metro;

namespace {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
bool writeFile(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary);
    f << text;
    return static_cast<bool>(f.flush());
}

struct Options {
    std::map<std::string, std::string> values;
    std::string get(const std::string& k, const std::string& fallback) const {
        auto i = values.find(k);
        return i == values.end() ? fallback : i->second;
    }
};

int fail(const std::string& why) {
    std::cerr << "metrosim: " << why << "\n";
    return 1;
}

std::string open(const Options& o, Simulation& sim) {
    if (const std::string path = o.get("load", ""); !path.empty()) {
        std::string text;
        if (!readFile(path, text)) return "cannot read " + path;
        return sim.load(text);
    }
    const std::string path = o.get("scenario", "Simulation/Data/prototype_district.json");
    const size_t slash = path.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    std::string scenarioText, types;
    if (!readFile(path, scenarioText)) return "cannot read " + path;
    if (!readFile(folder + "incident_types.json", types)) return "cannot read " + folder + "incident_types.json";
    Scenario scenario;
    if (std::string problem = loadScenario(scenarioText, types, scenario); !problem.empty()) return problem;
    scenario.civilians = std::atoi(o.get("civilians", std::to_string(scenario.civilians)).c_str());
    return sim.create(scenario, std::strtoull(o.get("seed", "1").c_str(), nullptr, 10));
}

double seconds(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
}

/// Peak resident memory in MiB, or -1 where the platform does not report it.
double peakMemory() {
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("VmHWM:", 0) == 0) return std::atof(line.c_str() + 6) / 1024;
    return -1;
}

void report(const Simulation& sim) {
    const World& w = sim.w;
    std::printf("%s | %s | events processed %llu\n", w.scenario.name.c_str(), clockText(w.now).c_str(),
                static_cast<unsigned long long>(w.eventsProcessed));
    std::printf("state hash %016llx\n", static_cast<unsigned long long>(sim.stateHash()));
    std::map<std::string, std::array<int, 3>> byType;
    for (const auto& i : w.incidents) {
        auto& n = byType[at(w.scenario.incidentTypes, i.type).key];
        ++n[0];
        n[1] += i.status == IncidentStatus::Resolved;
        n[2] += i.status == IncidentStatus::Expired;
    }
    std::printf("%-26s %8s %9s %8s\n", "incident", "total", "resolved", "expired");
    for (const auto& [k, n] : byType) std::printf("%-26s %8d %9d %8d\n", k.c_str(), n[0], n[1], n[2]);
    std::printf("\n%-24s %5s/%-5s %8s %8s %8s %7s %11s\n", "agency", "staff", "auth", "resolved", "expired", "resp min", "reput.",
                "balance");
    for (const auto& a : w.agencies)
        std::printf("%-24s %5d/%-5d %8d %8d %8.1f %7.2f %11.0f\n", a.shortName.c_str(), sim.headcount(a), a.authorisedStrength,
                    a.stats.resolved, a.stats.expired, a.stats.responses ? a.stats.responseSeconds / a.stats.responses / 60 : 0.0,
                    a.reputation, a.balance);
    std::array<int, kRecoveryStageCount> stages{};
    double longest = 0;
    for (const auto& d : w.damages) {
        ++stages[idx(d.stage)];
        if (d.stage == RecoveryStage::Reopened)
            longest = std::max(longest, static_cast<double>(d.reached[7] - d.reached[0]) / kDay);
    }
    std::printf("\ndamage records:");
    for (int i = 0; i < kRecoveryStageCount; ++i) std::printf(" %s %d", kRecoveryStageNames[i], stages[static_cast<size_t>(i)]);
    std::printf("\nlongest completed recovery %.0f days | recovery funds %.0f | spent %.0f\n", longest, w.recoveryFunds,
                w.recoverySpent);
    std::printf("trips: walk %lld, drive %lld, transit %lld | reroutes %lld | detours %lld\n",
                static_cast<long long>(w.tripsByMode[0]), static_cast<long long>(w.tripsByMode[1]),
                static_cast<long long>(w.tripsByMode[2]), static_cast<long long>(w.reroutes),
                static_cast<long long>(w.strandedTrips));
    if (!w.days.empty()) std::printf("public confidence %.3f -> %.3f\n", w.days.front().confidence, w.days.back().confidence);
}

/// Reads commands from a JSON array of {day, type, a, b, c, x}, sorted by day.
std::string readCommands(const std::string& path, std::vector<Command>& out) {
    std::string text, error;
    if (!readFile(path, text)) return "cannot read " + path;
    Json root;
    if (!parseJson(text, root, error)) return error;
    for (const auto& i : root.items) {
        Command c;
        const Json *day = i.find("day"), *type = i.find("type"), *x = i.find("x");
        const int kind = type ? indexOfName(kCommandNames, type->asString()) : -1;
        if (!day || kind < 0) return "each command needs a day and a known type";
        c.t = static_cast<SimTime>(day->asDouble() * kDay);
        c.type = static_cast<CommandType>(kind);
        for (auto [key, slot] : {std::pair{"a", &c.a}, std::pair{"b", &c.b}, std::pair{"c", &c.c}})
            if (const Json* v = i.find(key)) *slot = static_cast<Id>(v->asInt());
        if (x) c.x = x->asDouble();
        out.push_back(c);
    }
    return {};
}

/// Line protocol for the command centre: one JSON request per line, one JSON reply per line.
int serve(Simulation& sim) {
    std::string line, error;
    while (std::getline(std::cin, line)) {
        Json q;
        std::string reply;
        const auto problem = [&](const std::string& why) {
            reply = "{\"error\":";
            appendQuoted(reply, why);
            reply += '}';
        };
        const auto text = [&](const char* k) { return q.find(k) ? q.find(k)->asString() : std::string(); };
        const auto number = [&](const char* k, double d) { return q.find(k) ? q.find(k)->asDouble(d) : d; };
        const auto id = [&](const char* k) {
            const double v = number(k, -1);
            return v >= -1 && v < 2e9 ? static_cast<Id>(v) : kNone;
        };
        if (!parseJson(line, q, error))
            problem(error);
        else if (const std::string op = text("op"); op == "map")
            reply = mapJson(sim);
        else if (op == "state")
            reply = stateJson(sim);
        else if (op == "detail")
            reply = detailJson(sim, text("kind"), id("id"));
        else if (op == "advance") {
            const double dt = number("seconds", 0);
            if (!(dt >= 0 && dt <= 366.0 * kDay))
                problem("can advance by at most one year at a time");
            else
                sim.advance(static_cast<SimTime>(dt)), reply = "{\"now\":" + std::to_string(sim.w.now) + "}";
        } else if (op == "command") {
            Command c;
            const int kind = indexOfName(kCommandNames, text("type"));
            c.type = kind < 0 ? CommandType::Count : static_cast<CommandType>(kind);
            c.a = id("a"), c.b = id("b"), c.c = id("c"), c.x = number("x", 0);
            const std::string refused = sim.apply(c);
            if (refused.empty())
                reply = "{\"ok\":true}";
            else
                problem(refused);
        } else if (op == "save")
            reply = sim.save();
        else if (op == "load") {
            const std::string bad = sim.load(text("text"));
            if (bad.empty())
                reply = "{\"ok\":true}";
            else
                problem(bad);
        } else
            problem("unknown op");
        std::cout << reply << '\n' << std::flush;
    }
    return 0;
}

/// Appoints the best or the weakest eligible people as chief and deputies through ordinary commands.
void reshuffle(Simulation& sim, Id agency, bool best) {
    std::vector<std::pair<double, Id>> pool;
    for (const auto& o : sim.w.officials)
        if (o.available && o.agency == agency)
            pool.push_back({(best ? -1 : 1) * (0.5 * o.leadership + 0.2 * o.communication + 0.3 * o.integrity), o.id});
    std::sort(pool.begin(), pool.end());
    for (Id post = 0; post < sizeOf(at(sim.w.agencies, agency).positions) && post < sizeOf(pool); ++post) {
        if (at(at(sim.w.agencies, agency).positions, post).role > PostRole::Deputy) break;
        sim.apply({0, CommandType::AppointLeader, agency, post, at(pool, post).second, 0}); // refused when nothing would change
    }
}

/// Compares leadership decisions in otherwise identical cities, 30, 90 and 365 days after the decision.
int leadership(const Options& o, const Simulation& first) {
    const int seeds = std::max(1, std::atoi(o.get("seeds", "4").c_str()));
    Id agency = kNone;
    for (const auto& a : first.w.agencies)
        if (a.key == o.get("agency", first.w.agencies[0].key)) agency = a.id;
    if (agency == kNone) return fail("unknown agency '" + o.get("agency", "") + "'");
    constexpr const char* names[] = {"unchanged", "strongest team", "weakest team", "chief every 60 days"};
    constexpr int days[] = {30, 90, 365};
    std::array<std::array<AgencyMeasures, 3>, 4> sum{};
    std::array<std::array<double, 3>, 4> response{}, closing{};
    for (int k = 0; k < seeds; ++k) {
        Simulation start;
        if (std::string problem = start.create(first.w.scenario, first.w.seed + static_cast<uint64_t>(k)); !problem.empty())
            return fail(problem);
        start.advanceTo(10 * kDay);
        const AgencyMeasures before = measure(start, agency);
        for (size_t v = 0; v < sum.size(); ++v) {
            Simulation sim = start;
            if (v == 1 || v == 2) reshuffle(sim, agency, v == 1);
            for (size_t h = 0; h < 3; ++h) {
                const SimTime until = start.w.now + days[h] * kDay;
                while (sim.w.now < until) {
                    if (v == 3 && (sim.w.now - start.w.now) % (60 * kDay) == 0)
                        sim.apply({0, CommandType::DismissLeader, agency, 0, kNone, 0});
                    sim.advanceTo(std::min(until, sim.w.now + 30 * kDay));
                }
                const AgencyMeasures m = measure(sim, agency);
                AgencyMeasures& s = sum[v][h];
                s.command += m.command / seeds, s.morale += m.morale / seeds, s.skill += m.skill / seeds;
                s.culture += m.culture / seeds, s.reputation += m.reputation / seeds, s.confidence += m.confidence / seeds;
                s.balance += (m.balance - before.balance) / seeds;
                s.left += m.left - before.left;
                response[v][h] +=
                    (m.responseMinutes - before.responseMinutes) / std::max(1, m.responses - before.responses) / seeds;
                closing[v][h] += (m.closingMinutes - before.closingMinutes) / std::max(1, m.resolved - before.resolved) / seeds;
            }
        }
    }
    std::printf("%s, %s, mean of %d paired cities\n", first.w.scenario.name.c_str(), at(first.w.agencies, agency).name.c_str(),
                seeds);
    std::printf("%-20s %5s %8s %7s %6s %8s %7s %11s %6s %9s %9s %10s\n", "decision", "days", "command", "morale", "skill",
                "culture", "stand.", "confidence", "left", "arrive m", "close min", "balance +");
    for (size_t h = 0; h < 3; ++h)
        for (size_t v = 0; v < sum.size(); ++v) {
            const AgencyMeasures& s = sum[v][h];
            std::printf("%-20s %5d %8.3f %7.3f %6.3f %8.3f %7.3f %11.3f %6.1f %9.2f %9.1f %10.0f\n", names[v], days[h], s.command,
                        s.morale, s.skill, s.culture, s.reputation, s.confidence, static_cast<double>(s.left) / seeds,
                        response[v][h], closing[v][h], s.balance);
        }
    return 0;
}

constexpr const char* kHelp = R"(metrosim <command> [--option value]...

  run     --days N [--commands file.json] [--save file]   simulate and print a report
  replay  --load file                                     rebuild a save from its seed and command log, compare hashes
  bench   --days N                                        measure throughput and memory
  log     --days N [--level 0|1|2]                        simulate and print the last log entries
  leadership [--agency key] [--seeds N]                   compare leadership decisions after 30, 90 and 365 days
  serve                                                   JSON line protocol on stdin/stdout

Common options: --scenario file.json  --seed N  --civilians N  --load save.json
)";

} // namespace

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    const std::string command = argc > 1 ? argv[1] : "help";
    Options o;
    for (int i = 2; i < argc; i += 2) {
        const std::string key = argv[i];
        if (key.rfind("--", 0) != 0 || i + 1 >= argc) return fail("expected --option value, got '" + key + "'");
        o.values[key.substr(2)] = argv[i + 1];
    }
    if (command == "help" || command == "--help") {
        std::cout << kHelp;
        return 0;
    }

    Simulation sim;
    if (std::string problem = open(o, sim); !problem.empty()) return fail(problem);
    const double days = std::atof(o.get("days", "30").c_str());
    if (!(days >= 0 && days <= 36500)) return fail("--days must be between 0 and 36500");
    const SimTime end = sim.w.now + static_cast<SimTime>(days * kDay);

    if (command == "serve") return serve(sim);
    if (command == "leadership") return leadership(o, sim);
    if (command == "run") {
        std::vector<Command> commands;
        if (const std::string path = o.get("commands", ""); !path.empty())
            if (std::string problem = readCommands(path, commands); !problem.empty()) return fail(path + ": " + problem);
        for (const auto& c : commands) {
            if (c.t > end) break;
            sim.advanceTo(c.t);
            if (std::string refused = sim.apply(c); !refused.empty())
                return fail(std::string(kCommandNames[idx(c.type)]) + " refused: " + refused);
        }
        sim.advanceTo(end);
        report(sim);
        if (const std::string path = o.get("save", ""); !path.empty() && !writeFile(path, sim.save()))
            return fail("cannot write " + path);
        return 0;
    }
    if (command == "replay") {
        if (sim.w.migratedFrom)
            return fail("this city was converted from save version " + std::to_string(sim.w.migratedFrom) +
                        " and cannot be replayed");
        Simulation again;
        if (std::string problem = again.create(sim.w.scenario, sim.w.seed); !problem.empty()) return fail(problem);
        for (const auto& c : sim.w.commands) {
            again.advanceTo(c.t);
            if (std::string refused = again.apply(c); !refused.empty()) return fail("replay refused a command: " + refused);
        }
        again.advanceTo(sim.w.now);
        const bool same = again.stateHash() == sim.stateHash();
        std::printf("%s: %zu commands, %s\n", same ? "identical" : "DIFFERENT", sim.w.commands.size(),
                    clockText(sim.w.now).c_str());
        return same ? 0 : 2;
    }
    if (command == "bench") {
        const auto start = std::chrono::steady_clock::now();
        sim.advanceTo(end);
        const double run = seconds(start);
        const auto saveStart = std::chrono::steady_clock::now();
        const std::string text = sim.save();
        const double save = seconds(saveStart);
        Simulation copy;
        const auto loadStart = std::chrono::steady_clock::now();
        if (std::string problem = copy.load(text); !problem.empty()) return fail(problem);
        std::printf("{\"scenario\":\"%s\",\"civilians\":%zu,\"personnel\":%zu,\"days\":%g,\"seconds\":%.3f,\"events\":%llu,"
                    "\"events_per_second\":%.0f,"
                    "\"times_real_time\":%.0f,\"save_mib\":%.2f,\"save_seconds\":%.3f,\"load_seconds\":%.3f,\"peak_mib\":%.1f}\n",
                    sim.w.scenario.key.c_str(), sim.w.civilians.size(), sim.w.people.size(), days, run,
                    static_cast<unsigned long long>(sim.w.eventsProcessed), static_cast<double>(sim.w.eventsProcessed) / run,
                    days * 86400 / run, static_cast<double>(text.size()) / 1048576, save, seconds(loadStart), peakMemory());
        return 0;
    }
    if (command == "log") {
        sim.advanceTo(end);
        const int level = std::atoi(o.get("level", "0").c_str());
        for (const auto& e : sim.w.log)
            if (e.level >= level)
                std::printf("%-24s %-14s %s\n", clockText(e.t).c_str(), nameOf(kLogCategoryNames, e.category), e.text.c_str());
        return 0;
    }
    return fail("unknown command '" + command + "'; try: metrosim help");
}
