// SPDX-License-Identifier: Apache-2.0
// metrosim: headless runner. `metrosim help` lists the commands.
#include "Emergency/Demonstration.h"
#include "Establishment/Establishment.h"
#include "Establishment/View.h"
#include "World/Replay.h"
#include "World/View.h"
#include "Transportation/Town12Graph.h"
#include "Operations.h"
#include "Watch.h"
#include "Encounters.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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

// Standalone route inspection uses the verified imported network only.
// Never start the legacy city for Town12 route requests.
int town12Route(const Options& options) {
    std::string text, error;
    const auto path = options.get("graph", "");
    if (path.empty() || !readFile(path, text)) return fail("town12-route requires --graph town12-lanes.json");
    town12::Graph graph;
    if (!graph.load(text, error)) return fail(error);
    if (graph.sourceHash != "f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e")
        return fail("Town12 source hash does not match the pinned map");
    auto resolve = [&](const std::string& raw) {
        town12::Key key{};
        std::string_view rest(raw);
        for (size_t i = 0; i < key.size(); ++i) {
            const size_t comma = rest.find(',');
            if ((i < key.size() - 1) != (comma != std::string_view::npos)) return graph.lanes.size();
            const auto item = rest.substr(0, comma);
            const auto parse = std::from_chars(item.data(), item.data() + item.size(), key[i]);
            if (parse.ec != std::errc() || parse.ptr != item.data() + item.size()) return graph.lanes.size();
            if (comma != std::string_view::npos) rest.remove_prefix(comma + 1);
        }
        const auto where =
            std::find_if(graph.lanes.begin(), graph.lanes.end(), [&](const town12::Lane& lane) { return lane.key == key; });
        return static_cast<size_t>(where - graph.lanes.begin());
    };
    const auto from = options.get("from", ""), to = options.get("to", "");
    if (from.empty() && to.empty()) {
        size_t points = 0, links = 0;
        for (const auto& lane : graph.lanes) {
            points += lane.samples.size();
            links += lane.next.size();
        }
        std::printf("{\"map\":\"Town12\",\"lanes\":%zu,\"points\":%zu,\"links\":%zu,\"runtime_integrated\":false}\n",
                    graph.lanes.size(), points, links);
        return 0;
    }
    const size_t a = resolve(from), b = resolve(to);
    if (a >= graph.lanes.size() || b >= graph.lanes.size())
        return fail("--from and --to must be road,section,lane keys in the verified graph");
    const town12::Route route = graph.route(a, b);
    if (route.lanes.empty()) {
        std::cout << "{\"reachable\":false,\"lanes\":[]}\n";
        return 0;
    }
    JsonWriter writer;
    writer.write(route.metres);
    std::cout << "{\"reachable\":true,\"metres\":" << writer.out << ",\"lanes\":[";
    for (size_t i = 0; i < route.lanes.size(); ++i) {
        JsonWriter keyWriter;
        keyWriter.write(graph.lanes[route.lanes[i]].key);
        if (i) std::cout << ',';
        std::cout << keyWriter.out;
    }
    std::cout << "]}\n";
    return 0;
}

/// Reads the map of a scenario that has one, from the folder "maps" beside the scenario files.
std::string findMap(const std::string& folder, Scenario& scenario) {
    if (scenario.map.empty()) return {};
    const std::string file = folder + "maps/" + scenario.map + ".json";
    std::string text;
    if (!readFile(file, text)) return "cannot read " + file;
    return attachMap(text, scenario);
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
    if (std::string problem = findMap(folder, scenario); !problem.empty()) return problem;
    if (const double all = std::atof(o.get("residents", "0").c_str()); all > 0) { // represented, spread as in the scenario
        double now = 0;
        for (const auto& d : scenario.districts) now += d.representedResidents;
        for (auto& d : scenario.districts) d.representedResidents *= all / now;
    }
    scenario.civilians = std::atoi(o.get("civilians", std::to_string(scenario.civilians)).c_str());
    scenario.tuning.tension = std::atof(o.get("tension", std::to_string(scenario.tuning.tension)).c_str());
    if (const std::string name = o.get("profile", ""); !name.empty()) {
        const auto i = std::find(std::begin(kProfileNames), std::end(kProfileNames), name);
        if (i == std::end(kProfileNames)) return "unknown profile '" + name + "'; there are realism, action and high_intensity";
        scenario.tuning.profile = static_cast<Profile>(i - std::begin(kProfileNames));
    }
    const std::string demo = o.get("demo", "");
    const Demonstration* d = demonstration(demo);
    if (!demo.empty() && !d) return "unknown demonstration '" + demo + "'; `metrosim demo` lists them";
    if (d) prepareDemonstration(*d, scenario);
    return sim.create(scenario, std::strtoull(o.get("seed", "1").c_str(), nullptr, 10), o.get("officers", "on") != "off");
}

/// Runs a demonstration to its end and prints what happened, minute by minute. Half way it is saved, loaded and compared.
int demo(const Options& o) {
    const Demonstration* d = demonstration(o.get("name", ""));
    if (!d) {
        for (const auto& k : demonstrations()) std::printf("%-16s %s. %s.\n", k.key, k.name, k.about);
        std::printf(
            "\nmetrosim demo --name <key> runs one and reports; Tools/command_centre/server.py --demo <key> shows it in 3D.\n");
        return o.values.count("name") ? fail("unknown demonstration") : 0;
    }
    Options with = o;
    with.values["demo"] = d->key;
    with.values.try_emplace("scenario", "Simulation/Data/town12.json");
    with.values.try_emplace("seed", "7");
    Simulation sim;
    if (std::string problem = open(with, sim); !problem.empty()) return fail(problem);
    const Staged s = stageDemonstration(sim, *d);
    if (s.incident == kNone) return fail("the incident could not begin");
    const SimTime start = at(sim.w.incidents, s.incident).created;
    const auto minutes = [&](SimTime t) { return static_cast<double>(t - start) / 60; };
    std::printf("%s (%s, seed %llu)\n%.0f minutes after the start: %s, follow %s\n", d->name, d->key,
                static_cast<unsigned long long>(sim.w.seed), minutes(sim.w.now),
                s.reached ? "the moment to watch" : "nothing to watch came within four hours", s.follow.c_str());
    if (const std::string file = o.get("save", ""); !file.empty() && !writeFile(file, sim.save()))
        return fail("cannot write " + file);
    Simulation again;
    if (std::string problem = again.load(sim.save()); !problem.empty()) return fail(problem);
    const double hours = std::atof(o.get("hours", "12").c_str());
    for (Simulation* k : {&sim, &again}) k->advance(static_cast<SimTime>(hours * static_cast<double>(kHour)));
    const bool equal = sim.stateHash() == again.stateHash();
    const World& w = sim.w;
    for (const auto& q : w.emergency.scenes) {
        if (q.incident != s.incident) continue;
        for (const auto& n : q.notes) std::printf("  %5.0f min  %s\n", minutes(n.t), n.text.c_str());
        int recorded = 0;
        for (const auto& f : q.findings) recorded += f.recorded;
        std::printf("  scene %s, %d of %d findings recorded, %.0f spent\n", kSceneStageNames[idx(q.stage)], recorded,
                    sizeOf(q.findings), q.cost);
        for (const auto& k : q.services)
            std::printf("  %s: %s\n", at(w.agencies, k.agency).shortName.c_str(), kRoleLabels[idx(k.role)]);
    }
    for (const auto& q : w.emergency.searches) {
        if (q.incident != s.incident) continue;
        for (const auto& c : q.clues) std::printf("  %5.0f min  %s\n", minutes(c.t), c.text.c_str());
        std::printf("  search %s after %.0f min and %.1f crew hours\n", kSearchStageNames[idx(q.stage)],
                    minutes(q.ended ? q.ended : w.now), q.unitMinutes / 60);
    }
    for (const auto& p : w.society.patients)
        if (p.incident == s.incident)
            std::printf("  patient: %s%s\n", kCareStageNames[idx(p.stage)], p.outcome.empty() ? "" : (", " + p.outcome).c_str());
    std::printf("  incident %s: %s\n  saved and loaded during the operation: %s\n",
                kIncidentStatusNames[idx(at(w.incidents, s.incident).status)], at(w.incidents, s.incident).outcome.c_str(),
                equal ? "continues identically" : "DIFFERENT");
    return equal && s.reached ? 0 : 1;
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
    int setbacks = 0, standDowns = 0, stalled = 0;
    for (const auto& d : w.damages) setbacks += d.setbacks, standDowns += d.standDowns, stalled += d.stall != StallReason::None;
    std::printf("repairs standing still %d | set back by new damage %d | left unfinished %d\n", stalled, setbacks, standDowns);
    std::printf("trips: walk %lld, drive %lld, transit %lld | reroutes %lld | detours %lld\n",
                static_cast<long long>(w.tripsByMode[0]), static_cast<long long>(w.tripsByMode[1]),
                static_cast<long long>(w.tripsByMode[2]), static_cast<long long>(w.reroutes),
                static_cast<long long>(w.strandedTrips));
    if (!w.days.empty()) std::printf("public confidence %.3f -> %.3f\n", w.days.front().confidence, w.days.back().confidence);
}

/// Results for experiments: one JSON object. Unlike the views for players, it includes officials' hidden abilities.
std::string metrics(Simulation& sim) {
    using namespace est;
    const World& w = sim.w;
    const State& e = w.establishment;
    Establishment tool(sim);
    std::string out;
    {
        Obj j(out);
        j.str("scenario", w.scenario.key);
        j.integer("seed", static_cast<int64_t>(w.seed));
        j.integer("days", w.now / kDay);
        char hash[20];
        std::snprintf(hash, sizeof hash, "%016llx", static_cast<unsigned long long>(sim.stateHash()));
        j.str("hash", hash);
        j.num("confidence", w.days.empty() ? 0 : w.days.back().confidence);
        list(j.key("agencies"), w.agencies, [&](const Agency& ag) {
            const Institution& i = at(e.agencies, ag.id);
            Obj o(out);
            o.str("key", ag.key);
            o.integer("staff", sim.headcount(ag));
            o.num("balance", ag.balance, 0);
            o.integer("resolved", ag.stats.resolved);
            o.integer("expired", ag.stats.expired);
            o.integer("left", ag.stats.left);
            o.num("response_min", ag.stats.responses ? ag.stats.responseSeconds / ag.stats.responses / 60 : 0, 2);
            {
                Obj s(o.key("scores"));
                for (int k = 0; k < kMeasures; ++k) s.num(kMeasureNames[k], at(i.scores, k));
            }
            std::map<std::string, int> plans, orders;
            for (const auto& d : e.decisions)
                if (d.agency == ag.id) ++plans[nameOf(kPlanNames, d.plan)];
            double quality = 0, bought = 0, cost = 0;
            for (const auto& x : e.orders) {
                if (x.agency != ag.id) continue;
                ++orders[nameOf(kOrderStatusNames, x.status)];
                if (x.status != OrderStatus::Delivered) continue;
                quality += at(e.models, x.model).quality * x.quantity;
                bought += x.quantity;
                cost += x.paid;
            }
            {
                Obj s(o.key("decisions"));
                for (const auto& [k, n] : plans) s.integer(k.c_str(), n);
            }
            {
                Obj s(o.key("orders"));
                for (const auto& [k, n] : orders) s.integer(k.c_str(), n);
            }
            o.num("bought_quality", bought > 0 ? quality / bought : 0);
            o.num("bought_items", bought, 0);
            o.num("bought_cost", cost, 0);
            o.num("shortage", i.shortage);
            o.num("training_standard", i.trainingStandard);
            o.num("losses", i.losses, 0);
            o.num("turnover_cost", i.turnover, 0);
            o.num("division_cost", i.overheads, 0);
            {
                Obj s(o.key("spent"));
                for (int k = 0; k < kAccounts; ++k) s.num(kAccountNames[k], at(i.spent, k), 0);
            }
            std::vector<std::string> own;
            int dissolved = 0;
            for (const auto& d : e.divisions)
                if (d.agency == ag.id)
                    d.status == DivisionStatus::Dissolved ? void(++dissolved) : own.push_back(nameOf(kDivisionNames, d.kind));
            o.strings("divisions", own);
            o.integer("dissolved", dissolved);
            int cases = 0, upheld = 0, concerns = 0;
            for (const auto& c : e.cases) cases += c.agency == ag.id, upheld += c.agency == ag.id && c.upheld;
            for (const auto& c : e.concerns) concerns += c.agency == ag.id;
            o.integer("cases", cases);
            o.integer("cases_upheld", upheld);
            o.integer("concerns", concerns);
            list(o.key("chiefs"), i.chiefs, [&](const Tenure& t) {
                Obj s(out);
                s.str("name", at(w.officials, t.official).name);
                s.str("philosophy", nameOf(kPhilosophyNames, tool.profile(t.official).philosophy));
                s.num("competence", tool.competence(t.official));
                s.integer("from", t.from / kDay);
                s.integer("to", t.to < 0 ? -1 : t.to / kDay);
                s.flag("acting", t.acting);
                s.str("why", t.why);
            });
        });
    }
    return out;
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
        const CommandType kind = type ? est::commandByName(type->asString()) : CommandType::Count;
        if (!day || kind == CommandType::Count) return "each command needs a day and a known type";
        c.t = static_cast<SimTime>(day->asDouble() * kDay);
        c.type = kind;
        for (auto [key, slot] : {std::pair{"a", &c.a}, std::pair{"b", &c.b}, std::pair{"c", &c.c}})
            if (const Json* v = i.find(key)) *slot = static_cast<Id>(v->asInt());
        if (x) c.x = x->asDouble();
        out.push_back(c);
    }
    return {};
}

/// Line protocol for the command centre: one JSON request per line, one JSON reply per line.
// The unrestricted line-protocol command is retained for experiments and
// deterministic test fixtures. The playable HTTP client uses this role instead.
std::string ministerAuthority(const World& w, const Command& c) {
    const auto managed = [&](Id agency) {
        return agency >= 0 && agency < sizeOf(w.agencies) && est::ministerManaged(at(w.agencies, agency));
    };
    const auto boardManaged = [&](Id board) {
        return board >= 0 && board < sizeOf(w.establishment.searches) && managed(at(w.establishment.searches, board).agency);
    };
    const int type = static_cast<int>(c.type);
    if (type >= 64) {
        switch (static_cast<est::Directive>(type)) {
        case est::Directive::OpenSearch:
        case est::Directive::EvaluateChief:
            if (managed(c.a)) return {};
            break;
        case est::Directive::AttendBoard:
        case est::Directive::Interview:
        case est::Directive::CheckReferences:
        case est::Directive::CommissionAssessment:
            if (boardManaged(c.a)) return {};
            break;
        case est::Directive::AnswerConcern: {
            const bool valid = c.a >= 0 && c.a < sizeOf(w.establishment.concerns);
            if (valid && managed(at(w.establishment.concerns, c.a).agency)) return {};
            break;
        }
        case est::Directive::CommissionReview: // independent oversight, not orders to staff
        case est::Directive::ReportImpact:     // physical observation
            return {};
        default:
            break;
        }
    } else {
        switch (c.type) {
        case CommandType::AppointLeader:
        case CommandType::DismissLeader:
        case CommandType::SetPolicy:
            if (managed(c.a)) return {};
            break;
        case CommandType::SetBudgetShare:
        case CommandType::SetOversightFunding:
        case CommandType::DecideRequest:
        case CommandType::ReviewInvestigation:
        case CommandType::AnswerRecommendation:
        case CommandType::FocusOfficer:
        case CommandType::ReportPhysicalDamage:
        case CommandType::ReportImpact:
        case CommandType::ReportInjury:      // physical observations
        case CommandType::OperationsSetting: // the simulation refuses them outside of a campaign
        case CommandType::OperationsDeploy:
        case CommandType::OperationsOrder:
        case CommandType::OperationsRequest:
            return {};
        case CommandType::GroupMember: // only in Operations Mode, which the simulation checks itself
        case CommandType::GroupTask:
            return {};
        case CommandType::EstablishAirService: // paid for by the ministry, whoever flies; a new city has it set up beforehand
            return c.b == 1 ? "a helicopter has to be ordered" : "";
        default:
            break;
        }
    }
    return "outside the security minister's authority";
}

/// In a game, the city has its helicopters from the first day: one of the police and one for the injured. Everything else that
/// runs the simulation, such as a test or a study, gets the city of the scenario alone.
void startAir(Simulation& sim) {
    if (sim.w.now > 0 || !sim.w.society.enabled) return;
    Command together;
    together.type = CommandType::CommandTogether;
    sim.apply(together);
    for (const char* key : {"metropolitan_police", "fire_ems"})
        for (Id a = 0; a < sizeOf(sim.w.agencies); ++a)
            if (at(sim.w.agencies, a).key == key) {
                Command c;
                c.type = CommandType::EstablishAirService, c.a = a, c.b = 1;
                sim.apply(c); // refused where nothing can land, and the city goes without
            }
}

int serve(Simulation& sim, const std::string& demo, const std::string& scenarioPath) {
    std::string line, error;
    const Scenario beginning = sim.w.scenario; // for a new game
    const std::string folder = scenarioPath.substr(0, scenarioPath.find_last_of("/\\") + 1);
    Recorder recorder;
    Staged staged;
    if (const Demonstration* d = demonstration(demo)) staged = stageDemonstration(sim, *d);
    if (demo.empty()) startAir(sim);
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
        else if (op == "demo") {
            Obj o(reply);
            o.str("follow", staged.follow), o.integer("incident", staged.incident), o.flag("reached", staged.reached);
        } else if (op == "state")
            reply = stateJson(sim);
        else if (op == "detail")
            reply = detailJson(sim, text("kind"), id("id"));
        else if (op == "sites")
            reply = sitesJson(sim, number("x", 0), number("y", 0), SiteBudget{});
        else if (op == "interior") {
            const Id b = id("id");
            if (b < 0 || b >= sizeOf(sim.w.buildings))
                problem("no such building");
            else
                reply = interiorJson(sim, b);
        } else if (op == "entities")
            reply = entitiesJson(sim, number("x", 0), number("y", 0), EntityBudget{});
        else if (op == "replays")
            reply = recorder.listJson();
        else if (op == "replay")
            reply = recorder.framesJson(id("id"), static_cast<size_t>(std::max(0, id("from"))));
        else if (op == "advance") {
            const double dt = number("seconds", 0);
            if (!(dt >= 0 && dt <= 366.0 * kDay))
                problem("can advance by at most one year at a time");
            else
                reply = advanceWatching(sim, recorder, static_cast<SimTime>(dt), number("watch", 0) > 0);
        } else if (op == "command" || op == "minister_command") {
            Command c;
            c.type = est::commandByName(text("type"));
            c.a = id("a"), c.b = id("b"), c.c = id("c"), c.x = number("x", 0);
            std::string refused = op == "minister_command" ? ministerAuthority(sim.w, c) : std::string{};
            if (refused.empty()) refused = sim.apply(c);
            if (refused.empty())
                reply = "{\"ok\":true}";
            else
                problem(refused);
        } else if (op == "new") {
            Scenario s = beginning;
            s.tuning.tension = std::clamp(number("tension", s.tuning.tension), 0.0, 1.0);
            s.tuning.profile =
                static_cast<Profile>(std::clamp(static_cast<int>(number("profile", static_cast<int>(s.tuning.profile))), 0, 2));
            // The running city holds its map no longer in the form in which it was read, so a new one reads it again. Only
            // then does the old city go.
            std::string bad = findMap(folder, s);
            if (bad.empty()) bad = sim.create(s, static_cast<uint64_t>(std::max(1.0, number("seed", 1))));
            if (bad.empty() && number("air", 1) > 0) startAir(sim);
            if (bad.empty() && number("operations", 0) > 0) bad = openCampaign(sim);
            recorder.clear();
            if (bad.empty())
                reply = "{\"ok\":true}";
            else
                problem(bad);
        } else if (op == "next") { // what is left of the pause between two operations
            const Campaign& k = sim.w.campaign;
            if (!k.on || k.next == 0)
                problem("an operation is under way");
            else {
                for (int n = 0; n < 3 && k.next; ++n) // the first one may only find that it is the wrong time of the day
                    recorder.advance(sim, std::max<SimTime>(0, k.next - sim.w.now) + 1);
                reply = "{\"ok\":true}";
            }
        } else if (op == "save")
            reply = sim.save();
        else if (op == "load") {
            const std::string bad = sim.load(text("text"));
            recorder.clear();
            if (bad.empty())
                reply = std::string("{\"ok\":true,\"operations\":") + (sim.w.campaign.on ? "true}" : "false}");
            else
                problem(bad);
        } else
            problem("unknown op");
        std::cout << reply << '\n' << std::flush;
    }
    return 0;
}

/// Runs a city while watching its officers, and prints one JSON object with what they did and how well.
int evaluateOfficers(const Options& o, Simulation& sim, SimTime end) {
    if (!sim.minds()) return fail("this city has no individual officers");
    const std::string without = o.get("without", "");
    OfficerModel& model = sim.w.officerModel;
    if (without == "planning")
        model.planning = false;
    else if (without == "learning")
        model.learning = false;
    else if (without == "uncertainty")
        model.uncertainty = false;
    else if (without == "deliberation")
        model.deliberate = false;
    else if (!without.empty())
        return fail("--without takes planning, learning, uncertainty or deliberation");

    // Time spent on each activity, counted separately in even and odd weeks so that people can be compared with themselves.
    using Profile = std::array<double, kActivityCount>;
    std::vector<std::array<Profile, 2>> seen;
    int64_t samples = 0, broken = 0;
    std::array<int64_t, kDutyModeCount> modes{};
    double seconds_ = 0;
    while (sim.w.now < end) {
        const auto start = std::chrono::steady_clock::now();
        sim.advanceTo(std::min(end, sim.w.now + 10 * kMinute));
        seconds_ += seconds(start);
        seen.resize(sim.w.people.size());
        for (const auto& p : sim.w.people) {
            const Officer& m = sim.officer(p.id);
            if (m.mode == DutyMode::OffDuty || m.mode == DutyMode::Unavailable) {
                broken += m.activity != Activity::None || p.unit != kNone;
                continue;
            }
            ++samples;
            ++modes[idx(m.mode)];
            const UnitStatus s = p.unit == kNone ? UnitStatus::Station : at(sim.w.units, p.unit).status;
            const bool out = s == UnitStatus::Responding || s == UnitStatus::OnScene;
            broken += !allowed(m.mode, m.activity) || out != (m.mode == DutyMode::Incident) || m.plan.size() >= kPlanSteps;
            at(seen, p.id)[static_cast<size_t>(sim.w.now / (7 * kDay) % 2)][idx(m.activity)] += 1;
        }
    }

    // Routine activities people choose for themselves. Similarity is 1 minus half the summed difference in shares.
    constexpr Activity routine[] = {Activity::Contact, Activity::Rest,    Activity::Study,
                                    Activity::Peer,    Activity::CheckIn, Activity::Desk};
    std::vector<std::pair<Id, std::array<Profile, 2>>> shares;
    for (Id i = 0; i < sizeOf(seen); ++i) {
        std::array<Profile, 2> q = at(seen, i);
        bool enough = true;
        for (auto& half : q) {
            double sum = 0;
            for (Activity a : routine) sum += half[idx(a)];
            enough &= sum >= 60;
            for (double& v : half) v /= std::max(1.0, sum);
        }
        if (enough) shares.push_back({i, q});
    }
    const auto alike = [&](const Profile& a, const Profile& b) {
        double d = 0;
        for (Activity k : routine) d += std::abs(a[idx(k)] - b[idx(k)]);
        return 1 - d / 2;
    };
    double self = 0, others = 0;
    int64_t pairs = 0;
    for (size_t i = 0; i < shares.size(); ++i) {
        self += alike(shares[i].second[0], shares[i].second[1]);
        for (size_t j = 0; j < shares.size(); ++j)
            if (i != j) others += alike(shares[i].second[0], shares[j].second[1]), ++pairs;
    }
    const auto correlation = [&](Trait t, Activity a) {
        double n = 0, x = 0, y = 0, xx = 0, yy = 0, xy = 0;
        for (const auto& [id, q] : shares) {
            const double u = sim.officer(id).trait(t), v = (q[0][idx(a)] + q[1][idx(a)]) / 2;
            ++n, x += u, y += v, xx += u * u, yy += v * v, xy += u * v;
        }
        const double d = (n * xx - x * x) * (n * yy - y * y);
        return d > 0 ? (n * xy - x * y) / std::sqrt(d) : 0.0;
    };

    const World& w = sim.w;
    const OfficerStats& s = w.officerStats;
    std::string out = "{";
    const auto num = [&](const char* k, auto value) {
        const auto v = static_cast<double>(value);
        if (out.size() > 1) out += ',';
        appendQuoted(out, k);
        out += ':';
        appendNumber(out, std::isfinite(v) ? std::round(v * 1e5) / 1e5 : 0);
    };
    const auto ratio = [](auto a, auto b) { return b > 0 ? static_cast<double>(a) / static_cast<double>(b) : 0; };
    const double days = static_cast<double>(w.now) / kDay;
    num("days", days);
    num("personnel", sizeOf(w.people));
    num("seconds", seconds_);
    num("consistency_self", ratio(self, static_cast<double>(shares.size())));
    num("consistency_others", ratio(others, static_cast<double>(pairs)));
    num("officers_compared", static_cast<double>(shares.size()));
    num("extraversion_contact", correlation(Trait::Extraversion, Activity::Contact));
    num("extraversion_peer", correlation(Trait::Extraversion, Activity::Peer));
    num("openness_study", correlation(Trait::Openness, Activity::Study));
    num("conscientiousness_check_in", correlation(Trait::Conscientiousness, Activity::CheckIn));
    num("state_samples", static_cast<double>(samples));
    num("state_violations", static_cast<double>(broken));
    num("refused_transitions", static_cast<double>(s.refusedTransitions));
    num("decisions_per_day", static_cast<double>(s.decisions) / days);
    num("planned_share", ratio(s.planned, s.decisions));
    num("scenes", static_cast<double>(s.scenes));
    num("best_choice_share", ratio(s.bestChoices, s.sceneChoices));
    num("regret", ratio(s.regret, s.sceneChoices));
    num("first_error", ratio(s.firstError, s.scenes));
    num("belief_error", ratio(s.beliefError, s.sceneChoices));
    num("tension_relief", ratio(s.relief, s.scenes));
    num("help_recall", ratio(s.helpAskedNeeded, s.helpNeeded));
    num("help_precision", ratio(s.helpAskedNeeded, s.helpAsked));
    num("contacts_per_day", static_cast<double>(s.contacts) / days);
    num("contacts_good", ratio(s.contactsGood, s.contacts));
    num("report_accuracy", ratio(s.reportAccuracy, s.reports));
    num("reports_filed", static_cast<double>(s.reports));
    num("messages_understood", 1 - ratio(s.garbled, s.messages));
    for (size_t i = 0; i < kRuleCount; ++i)
        num((std::string("rule_") + kRuleNames[i]).c_str(), 1 - ratio(s.breaches[i], s.occasions[i]));
    num("mistakes", s.mistakes), num("misconduct", s.misconduct), num("misconduct_known", s.misconductKnown);
    num("upheld", s.upheld), num("upheld_wrongly", s.upheldWrongly), num("unfounded", s.unfounded);
    for (size_t i = 1; i < kSanctionCount; ++i) num((std::string("sanction_") + kSanctionNames[i]).c_str(), s.sanctions[i]);
    for (size_t i = 0; i < kApproachCount; ++i)
        num((std::string("approach_") + kApproachNames[i]).c_str(), ratio(s.approaches[i], s.sceneChoices));
    for (size_t i = 0; i < kDutyModeCount; ++i) num((std::string("mode_") + kDutyModeNames[i]).c_str(), ratio(modes[i], samples));
    for (size_t i = 1; i < kActivityCount; ++i)
        num((std::string("done_") + kActivityNames[i]).c_str(), static_cast<double>(s.done[i]) / days);
    double stress = 0, health = 0, morale = 0, fatigue = 0, serving = 0, deescalation = 0;
    for (const auto& p : w.people)
        if (p.status < PersonStatus::Retired)
            ++serving, stress += sim.officer(p.id).stress, health += sim.officer(p.id).health, morale += p.morale,
                fatigue += p.fatigue, deescalation += sim.officer(p.id).skill(Craft::DeEscalation);
    num("stress", stress / serving), num("health", health / serving), num("morale", morale / serving);
    num("fatigue", fatigue / serving), num("de_escalation", deescalation / serving);
    int resolved = 0, casualties = 0;
    double response = 0, answered = 0, confidence = 0;
    for (const auto& a : w.agencies)
        resolved += a.stats.resolved, response += a.stats.responseSeconds, answered += a.stats.responses;
    for (const auto& i : w.incidents) casualties += i.casualties;
    for (const auto& d : w.districts) confidence += d.confidence / static_cast<double>(w.districts.size());
    num("resolved", resolved), num("casualties", casualties), num("response_minutes", ratio(response, answered) / 60);
    num("confidence", confidence);
    std::cout << out << "}\n";
    return 0;
}

/// Appoints the best or the weakest eligible people as chief and deputies through ordinary commands.
void reshuffle(Simulation& sim, Id agency, bool best) {
    std::vector<std::pair<double, Id>> pool;
    for (const auto& o : sim.w.officials)
        if (o.available && o.agency == agency)
            pool.push_back({(best ? -1 : 1) * (0.5 * o.leadership + 0.2 * o.communication + 0.3 * o.integrity), o.id});
    std::sort(pool.begin(), pool.end());
    if (!pool.empty()) sim.apply({0, CommandType::AppointLeader, agency, 0, pool[0].second, 0}); // refused if already chief
}

/// Compares leadership decisions in otherwise identical cities, 30, 90 and 365 days after the decision.
int leadership(const Options& o, const Simulation& first) {
    const int seeds = std::max(1, std::atoi(o.get("seeds", "4").c_str()));
    Id agency = kNone;
    for (const auto& a : first.w.agencies)
        if (a.key == o.get("agency", first.w.agencies[0].key)) agency = a.id;
    if (agency == kNone) return fail("unknown agency '" + o.get("agency", "") + "'");
    constexpr const char* names[] = {"unchanged", "strongest chief", "weakest chief", "chief every 60 days"};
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

/// What a population means for the services. Two days to settle, then hour by hour.
int scale(Simulation& sim, double days) {
    const World& w = sim.w;
    sim.advance(2 * kDay);
    const size_t first = w.incidents.size(), firstOffence = w.society.offences.size();
    const SimTime from = w.now, to = from + static_cast<SimTime>(days * kDay);
    double open = 0, busy = 0, load = 0, samples = 0, unanswered = 0;
    int most = 0;
    const auto start = std::chrono::steady_clock::now();
    while (w.now < to) {
        sim.advance(10 * kMinute);
        int now = 0, crews = 0, out = 0;
        for (Id id : w.activeIncidents) {
            const Incident& i = at(w.incidents, id);
            if (i.status == IncidentStatus::Undetected || i.status == IncidentStatus::Administrative) continue;
            ++now;
            unanswered += i.units.empty() && w.now - i.reported > 15 * kMinute;
        }
        for (const auto& u : w.units) {
            if (u.status == UnitStatus::OffDuty || !at(w.agencies, u.agency).can[idx(Capability::Patrol)]) continue;
            ++crews, out += u.incident != kNone;
        }
        double street = 0;
        for (const auto& e : w.edges) street += std::min(1.5, e.load / std::max(1.0, e.capacity));
        open += now, most = std::max(most, now), busy += static_cast<double>(out) / std::max(1, crews);
        load += street / static_cast<double>(w.edges.size()), ++samples;
    }
    const double run = seconds(start), span = static_cast<double>(to - from) / kDay;
    int crimes = 0, emergencies = 0, answered = 0, serious = 0, expired = 0;
    double wait = 0, severity = 0;
    for (size_t k = first; k < w.incidents.size(); ++k) {
        const Incident& i = w.incidents[k];
        const IncidentTypeDef& t = at(w.scenario.incidentTypes, i.type);
        if (t.administrative || i.status == IncidentStatus::Undetected) continue;
        const bool crime = std::any_of(w.society.offences.begin(), w.society.offences.end(), [&](const Offence& o) {
            return o.incident == i.id && o.kind != OffenceKind::FalseReport;
        });
        crimes += crime;
        emergencies +=
            t.key == "medical_emergency" || t.key == "fire" || t.key == "traffic_collision" || t.key == "missing_person";
        severity += i.severity, serious += i.severity > 0.6, expired += i.status == IncidentStatus::Expired;
        if (i.arrived) wait += static_cast<double>(i.arrived - i.reported) / kMinute, ++answered;
    }
    int committed = 0, backlog = 0, detectives = 0;
    for (size_t k = firstOffence; k < w.society.offences.size(); ++k)
        committed += w.society.offences[k].stage == OffenceStage::Done;
    for (const auto& v : w.investigations) backlog += v.open;
    for (const auto& p : w.people) detectives += p.branch == Branch::Investigation && p.status == PersonStatus::Active;
    double represented = 0;
    for (const auto& d : w.districts) represented += d.representedResidents;
    const double count = std::max<double>(1, static_cast<double>(w.incidents.size() - first));
    std::printf("{\"represented\":%.0f,\"civilians\":%zu,\"seed\":%llu,\"days\":%.1f,\"offences_per_day\":%.1f,"
                "\"crimes_reported_per_day\":%.1f,\"emergencies_per_day\":%.1f,\"open_incidents\":%.1f,\"most_open\":%d,"
                "\"patrol_busy\":%.3f,\"response_min\":%.1f,\"unanswered\":%.2f,\"expired\":%d,\"mean_severity\":%.3f,"
                "\"serious_share\":%.3f,\"open_cases\":%d,\"investigators\":%d,\"traffic\":%.4f,\"seconds_per_day\":%.3f,"
                "\"peak_mib\":%.0f}\n",
                represented, w.civilians.size(), static_cast<unsigned long long>(w.seed), span, committed / span, crimes / span,
                emergencies / span, open / samples, most, busy / samples, wait / std::max(1, answered), unanswered / samples,
                expired, severity / count, serious / count, backlog, detectives, load / samples, run / span, peakMemory());
    return 0;
}

constexpr const char* kHelp = R"(metrosim <command> [--option value]...

  run     --days N [--commands file.json] [--save file]   simulate and print a report
  replay  --load file                                     rebuild a save from its seed and command log, compare hashes
  bench   --days N                                        measure throughput and memory
  scale   --days N [--residents N --civilians N]          crime, emergencies, workload and cost of a population
  metrics --days N [--commands file.json]                 results of every agency as JSON, for experiments
  catalogue                                               equipment models as JSON
  town12-route --graph file [--from road,section,lane --to road,section,lane]
                                                          inspect real Town12 directed lanes (not a city session)
  log     --days N [--level 0|1|2]                        simulate and print the last log entries
  encounters --days N                                     count what there is to see in a city that is left alone
  operations --count N [--save file]                      play that many operations of a new campaign and count what there was to see
  officers --days N [--without planning|learning|uncertainty|deliberation]
                                                          measure how officers behave and decide
  leadership [--agency key] [--seeds N]                   compare leadership decisions after 30, 90 and 365 days
  demo    [--name key] [--hours N] [--save file]          list the emergency demonstrations, or run one and report
  serve   [--demo key]                                    JSON line protocol on stdin/stdout

Common options: --scenario file.json  --seed N  --civilians N  --tension 0..1  --load save.json
                --profile realism|action|high_intensity   how often things come to a fight
                --officers off   a city without individual officers, as in version 1 saves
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

    if (command == "town12-route") return town12Route(o);
    if (command == "demo") return demo(o);

    Simulation sim;
    if (std::string problem = open(o, sim); !problem.empty()) return fail(problem);
    const double days = std::atof(o.get("days", "30").c_str());
    if (!(days >= 0 && days <= 36500)) return fail("--days must be between 0 and 36500");
    const SimTime end = sim.w.now + static_cast<SimTime>(days * kDay);

    if (command == "serve") return serve(sim, o.get("demo", ""), o.get("scenario", "Simulation/Data/prototype_district.json"));
    if (command == "leadership") return leadership(o, sim);
    if (command == "catalogue") {
        std::cout << est::catalogueJson(sim.w.establishment.models) << "\n";
        return 0;
    }
    if (command == "run" || command == "metrics") {
        std::vector<Command> commands;
        if (const std::string path = o.get("commands", ""); !path.empty())
            if (std::string problem = readCommands(path, commands); !problem.empty()) return fail(path + ": " + problem);
        for (const auto& c : commands) {
            if (c.t > end) break;
            sim.advanceTo(c.t);
            if (std::string refused = sim.apply(c); !refused.empty())
                return fail(std::string(est::commandName(c.type)) + " refused: " + refused);
        }
        sim.advanceTo(end);
        if (command == "run")
            report(sim);
        else
            std::cout << metrics(sim) << "\n";
        if (const std::string path = o.get("save", ""); !path.empty() && !writeFile(path, sim.save()))
            return fail("cannot write " + path);
        return 0;
    }
    if (command == "replay") {
        Simulation again;
        if (std::string problem = findMap(o.get("data", "Simulation/Data/"), sim.w.scenario); !problem.empty())
            return fail(problem);
        if (std::string problem = again.rebuild(sim.w); !problem.empty()) return fail(problem);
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
    if (command == "scale") return scale(sim, days);
    if (command == "encounters") {
        printEncounters(watchEncounters(sim, days), kProfileNames[idx(sim.w.scenario.tuning.profile)],
                        std::strtoull(o.get("seed", "1").c_str(), nullptr, 10));
        return 0;
    }
    if (command == "operations") {
        if (!sim.w.campaign.on)
            if (const std::string problem = openCampaign(sim); !problem.empty()) return fail(problem);
        std::cout << runOperations(sim, std::clamp(std::atoi(o.get("count", "10").c_str()), 1, 1000)) << "\n";
        if (const std::string path = o.get("save", ""); !path.empty() && !writeFile(path, sim.save()))
            return fail("cannot write " + path);
        return 0;
    }
    if (command == "officers") return evaluateOfficers(o, sim, end);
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
