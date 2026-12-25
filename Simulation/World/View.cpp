// SPDX-License-Identifier: Apache-2.0
#include "World/View.h"
#include "Institutions/Duties.h"
#include "Intelligence/Cognition.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace metro {

namespace {

/// Builds JSON objects field by field.
class Obj {
  public:
    explicit Obj(std::string& o) : out(o) { out += '{'; }
    ~Obj() { out += '}'; }
    Obj(const Obj&) = delete;
    Obj& operator=(const Obj&) = delete;
    std::string& key(const char* k) {
        if (!first) out += ',';
        first = false;
        appendQuoted(out, k);
        out += ':';
        return out;
    }
    void str(const char* k, std::string_view v) { appendQuoted(key(k), v); }
    void num(const char* k, double v, int decimals = 3) {
        const double p = decimals == 0 ? 1 : decimals == 1 ? 10 : decimals == 2 ? 100 : 1000;
        appendNumber(key(k), std::round(v * p) / p + 0.0);
    }
    void integer(const char* k, int64_t v) { key(k) += std::to_string(v); }
    void flag(const char* k, bool v) { key(k) += v ? "true" : "false"; }
    void strings(const char* k, const std::vector<std::string>& v, size_t last = 1000) {
        key(k) += '[';
        for (size_t i = v.size() > last ? v.size() - last : 0, n = 0; i < v.size(); ++i, ++n) {
            if (n) out += ',';
            appendQuoted(out, v[i]);
        }
        out += ']';
    }

  private:
    std::string& out;
    bool first = true;
};

template <class V, class F> void list(std::string& out, const V& items, F&& each) {
    out += '[';
    bool first = true;
    for (const auto& i : items) {
        const size_t before = out.size();
        if (!first) out += ',';
        const size_t start = out.size();
        each(i);
        if (out.size() == start)
            out.resize(before); // the callback skipped this item
        else
            first = false;
    }
    out += ']';
}

void officialSummary(const Official& o, std::string& out) {
    Obj j(out);
    j.integer("id", o.id);
    j.str("name", o.name);
    j.num("experience", o.experience, 0);
    j.num("leadership", o.leadership, 2);
    j.num("integrity", o.integrity, 2);
    j.num("crisis", o.crisis, 2);
    j.num("communication", o.communication, 2);
    j.num("loyalty", o.loyalty, 2);
    j.num("stress", o.stress, 2);
    j.num("mood", o.mood, 2);
    j.num("trust", o.directorTrust, 2);
    j.str("reason", o.lastReason);
}

} // namespace

std::string clockText(SimTime t) {
    const long long day = t / kDay, hour = t % kDay / kHour, minute = t % kHour / kMinute;
    char b[48];
    std::snprintf(b, sizeof b, "Year %lld, day %lld, %02lld:%02lld", day / kDaysPerYear + 1, day % kDaysPerYear + 1, hour,
                  minute);
    return b;
}

std::vector<AgentView> visibleAgents(const Simulation& sim, double ox, double oy, const FidelityBudget& budget) {
    std::vector<AgentView> agents;
    const World& w = sim.w;
    std::vector<std::pair<double, size_t>> order;
    for (Id i = 0; i < sizeOf(w.movers); ++i) {
        const Mover& m = at(w.movers, i);
        if (!m.active) continue;
        AgentView a;
        a.kind = m.kind;
        a.owner = m.owner;
        a.mover = i;
        sim.moverPosition(m, a.x, a.y, a.heading);
        order.push_back({std::hypot(a.x - ox, a.y - oy), agents.size()});
        agents.push_back(a);
    }
    std::sort(order.begin(), order.end());
    int full = 0, reduced = 0;
    std::vector<AgentView> ranked;
    ranked.reserve(agents.size());
    for (const auto& [d, i] : order) {
        AgentView a = agents[i];
        if (d <= budget.fullRadius && full < budget.maxFull)
            a.fidelity = Fidelity::Full, ++full;
        else if (d <= budget.reducedRadius && reduced < budget.maxReduced)
            a.fidelity = Fidelity::Reduced, ++reduced;
        ranked.push_back(a);
    }
    return ranked;
}

std::vector<std::pair<std::string, int>> worksiteProps(const Damage& d) {
    std::vector<std::pair<std::string, int>> p;
    if (d.stage == RecoveryStage::Reopened || d.stage == RecoveryStage::Occurred) return p;
    if (d.kind == TargetKind::Vehicle) {
        if (d.stage == RecoveryStage::Recorded) p.push_back({"tow_truck", 1});
        return p;
    }
    if (d.closesRoad || d.severity > 0.3) p.push_back({"barrier", 2 + static_cast<int>(d.severity * 6)});
    if (d.stage < RecoveryStage::Reconstructing) return p;
    p.push_back({"construction_worker", std::max(2, d.crews * 3)});
    p.push_back({d.kind == TargetKind::Prop ? "repair_van" : "dump_truck", std::max(1, d.crews / 2)});
    if (d.kind == TargetKind::Building) p.push_back({"scaffold", 2 + static_cast<int>(d.severity * 8)});
    if (d.kind == TargetKind::Road && d.severity > 0.3) p.push_back({"excavator", 1});
    return p;
}

AgencyMeasures measure(const Simulation& sim, Id agency) {
    const World& w = sim.w;
    const Agency& ag = at(w.agencies, agency);
    AgencyMeasures m;
    for (const auto& p : w.people)
        if (p.agency == agency && p.status < PersonStatus::Retired) ++m.strength, m.morale += p.morale, m.skill += p.skill;
    m.morale /= std::max(1, m.strength);
    m.skill /= std::max(1, m.strength);
    m.command = sim.commandMean(ag);
    m.culture = ag.culture;
    m.reputation = ag.reputation;
    m.balance = ag.balance;
    m.backlog = ag.backlog;
    m.left = ag.stats.left;
    m.responses = ag.stats.responses;
    m.responseMinutes = ag.stats.responseSeconds / 60;
    double residents = 0;
    for (const auto& d : w.districts) m.confidence += d.confidence * d.representedResidents, residents += d.representedResidents;
    m.confidence /= std::max(1.0, residents);
    for (const auto& i : w.incidents)
        if (i.lead == agency && i.status == IncidentStatus::Resolved && !i.work.empty())
            ++m.resolved, m.closingMinutes += static_cast<double>(i.closed - i.reported) / 60;
    return m;
}

std::string mapJson(const Simulation& sim) {
    const World& w = sim.w;
    std::string out;
    {
        Obj j(out);
        j.str("name", w.scenario.name);
        list(j.key("districts"), w.districts, [&](const District& d) {
            Obj o(out);
            o.integer("id", d.id);
            o.str("name", d.name);
            o.str("kind", kDistrictKindNames[idx(d.kind)]);
            o.num("x", d.x, 0);
            o.num("y", d.y, 0);
            o.num("w", d.width, 0);
            o.num("h", d.height, 0);
        });
        list(j.key("edges"), w.edges, [&](const Edge& e) {
            const Node &a = at(w.nodes, e.from), &b = at(w.nodes, e.to);
            Obj o(out);
            o.str("name", e.name);
            o.str("kind", kRoadKindNames[idx(e.kind)]);
            o.num("x1", a.x, 0);
            o.num("y1", a.y, 0);
            o.num("x2", b.x, 0);
            o.num("y2", b.y, 0);
        });
        list(j.key("buildings"), w.buildings, [&](const Building& b) {
            Obj o(out);
            o.integer("id", b.id);
            o.str("name", b.name);
            o.str("kind", kBuildingKindNames[idx(b.kind)]);
            o.integer("district", b.district);
            o.integer("agency", b.agency);
            o.num("x", b.x, 1);
            o.num("y", b.y, 1);
            o.num("w", b.width, 1);
            o.num("d", b.depth, 1);
            o.integer("floors", b.floors);
        });
        // Per agency and district: 0 no mandate, 1 supporting or on some roads only, 2 primary. Road and incident limits are
        // listed as text.
        list(j.key("jurisdiction"), w.agencies, [&](const Agency& ag) {
            Obj o(out);
            list(o.key("districts"), w.districts, [&](const District& d) {
                int level = 0;
                for (const auto& g : ag.jurisdiction)
                    if (g.districtKinds.empty() || std::find(g.districtKinds.begin(), g.districtKinds.end(),
                                                             kDistrictKindNames[idx(d.kind)]) != g.districtKinds.end())
                        level = std::max(level, g.primary && g.roadKinds.empty() ? 2 : 1);
                out += std::to_string(level);
            });
            std::vector<std::string> incidents, roads;
            for (const auto& g : ag.jurisdiction) {
                incidents.insert(incidents.end(), g.incidents.begin(), g.incidents.end());
                roads.insert(roads.end(), g.roadKinds.begin(), g.roadKinds.end());
            }
            for (auto* v : {&incidents, &roads})
                std::sort(v->begin(), v->end()), v->erase(std::unique(v->begin(), v->end()), v->end());
            o.strings("incidents", incidents);
            o.strings("roads", roads);
        });
        const auto names = [&](const char* key, const auto& table) {
            list(j.key(key), table, [&](const char* s) { appendQuoted(out, s); });
        };
        names("policies", kPolicyNames);
        names("priorities", kPriorityNames);
        names("reforms", kReformNames);
        names("branches", kBranchNames);
        names("duties", kDutyNames);
        names("options", kOptionNames);
        names("stages", kRecoveryStageNames);
        list(j.key("incident_types"), w.scenario.incidentTypes, [&](const IncidentTypeDef& t) {
            Obj o(out);
            o.str("key", t.key);
            o.str("label", t.label);
            o.flag("lawful", t.lawful);
            o.flag("administrative", t.administrative);
        });
    }
    return out;
}

std::string stateJson(const Simulation& sim) {
    const World& w = sim.w;
    std::string out;
    {
        Obj j(out);
        j.integer("now", w.now);
        j.str("clock", clockText(w.now));
        j.str("weather", nameOf(kWeatherNames, w.weather));
        double confidence = 0, residents = 0;
        for (const auto& d : w.districts)
            confidence += d.confidence * d.representedResidents, residents += d.representedResidents;
        j.num("confidence", residents > 0 ? confidence / residents : 0);
        j.num("economy", w.economyIndex);
        j.num("security_envelope", w.securityEnvelope, 0);
        j.num("recovery_funds", w.recoveryFunds, 0);
        j.num("recovery_annual", w.recoveryAnnual, 0);
        j.num("recovery_spent", w.recoverySpent, 0);
        j.num("materials", w.materials, 0);
        j.integer("reroutes", w.reroutes);
        list(j.key("priorities"), w.priorities, [&](double v) { appendNumber(out, v); });
        list(j.key("trips"), w.tripsByMode, [&](int64_t v) { out += std::to_string(v); });

        std::array<int, 5> states{};
        for (const auto& c : w.civilians) ++states[idx(c.state)];
        {
            Obj c(j.key("civilians"));
            for (size_t i = 0; i < states.size(); ++i) c.integer(kCivilianStateNames[i], states[i]);
        }
        list(j.key("districts"), w.districts, [&](const District& d) {
            Obj o(out);
            o.integer("id", d.id);
            o.num("confidence", d.confidence);
            o.num("commerce", d.commerceTrend, 1);
        });
        list(j.key("agencies"), w.agencies, [&](const Agency& ag) {
            Obj o(out);
            o.integer("id", ag.id);
            o.str("name", ag.name);
            o.str("short", ag.shortName);
            o.str("colour", ag.colour);
            o.integer("strength", sim.headcount(ag));
            o.integer("authorised", ag.authorisedStrength);
            int duty = 0, training = 0, hurt = 0, out_ = 0;
            for (const auto& p : w.people)
                if (p.agency == ag.id)
                    duty += p.onDuty && p.status == PersonStatus::Active, training += p.status == PersonStatus::Training,
                        hurt += p.status == PersonStatus::Injured;
            for (Id v : ag.vehicles)
                out_ += at(w.vehicles, v).status == VehicleStatus::AwaitingRepair ||
                        at(w.vehicles, v).status == VehicleStatus::InRepair;
            o.str("tier", nameOf(kAgencyTierNames, ag.tier));
            double morale = 0;
            int leave = 0, probation = 0, servicing = 0;
            std::array<int, kBranchCount> members{};
            std::array<int, kDutyCount> now{};
            for (const auto& p : w.people) {
                if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
                morale += p.morale;
                leave += p.leaveUntil > w.now;
                probation += p.probationUntil > 0;
                if (!sim.holdsPost(p)) ++members[idx(p.branch)];
                if (p.onDuty && p.status == PersonStatus::Active)
                    ++now[idx(p.unit != kNone ? at(w.units, p.unit).duty : deskDuty(p.branch))];
            }
            for (Id v : ag.vehicles) servicing += at(w.vehicles, v).status == VehicleStatus::Servicing;
            o.num("morale", morale / std::max(1, sim.headcount(ag)));
            o.num("command", sim.commandMean(ag));
            o.integer("on_leave", leave);
            o.integer("on_probation", probation);
            o.integer("servicing", servicing);
            o.num("backlog", ag.backlog, 0);
            o.num("dispatch", ag.dispatchQuality, 2);
            list(o.key("staffing"), ag.staffing, [&](double v) { appendNumber(out, std::round(v * 1000) / 1000); });
            list(o.key("members"), members, [&](int v) { out += std::to_string(v); });
            list(o.key("duties"), now, [&](int v) { out += std::to_string(v); });
            o.integer("on_duty", duty);
            o.integer("training", training);
            o.integer("injured", hurt);
            o.integer("vehicles_ready", sim.vehiclesReady(ag));
            o.integer("vehicles_out", out_);
            o.num("share", ag.budgetShare);
            o.num("balance", ag.balance, 0);
            o.num("reputation", ag.reputation);
            o.num("culture", ag.culture);
            o.integer("resolved", ag.stats.resolved);
            o.integer("expired", ag.stats.expired);
            o.integer("aid", ag.stats.mutualAid);
            o.num("response_min", ag.stats.responses ? ag.stats.responseSeconds / ag.stats.responses / 60 : 0, 1);
            list(o.key("directive"), ag.directive, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
            list(o.key("effective"), ag.effective, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
            list(o.key("cooperation"), ag.cooperation, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
            list(o.key("reforms"), ag.reforms, [&](const ReformProgress& r) {
                Obj f(out);
                f.str("kind", nameOf(kReformNames, r.kind));
                f.flag("complete", r.complete);
            });
            list(o.key("positions"), ag.positions, [&](const Position& p) {
                Obj f(out);
                f.str("title", p.title);
                f.str("role", nameOf(kPostRoleNames, p.role));
                f.flag("acting", p.acting);
                f.key("holder");
                if (p.holder == kNone)
                    out += "null";
                else
                    officialSummary(at(w.officials, p.holder), out);
            });
        });
        list(j.key("incidents"), w.activeIncidents, [&](Id id) {
            const Incident& i = at(w.incidents, id);
            if (i.status == IncidentStatus::Undetected) return; // nobody has told the Director yet
            const Node& n = at(w.nodes, i.node);
            Obj o(out);
            o.integer("id", i.id);
            o.str("type", at(w.scenario.incidentTypes, i.reportedType).label);
            o.flag("lawful", at(w.scenario.incidentTypes, i.reportedType).lawful);
            o.str("status", nameOf(kIncidentStatusNames, i.status));
            o.num("severity", i.certainty >= 1 ? i.severity : i.reportedSeverity, 2);
            o.num("certainty", i.certainty, 2);
            o.integer("lead", i.lead);
            o.integer("district", i.district);
            o.integer("units", sizeOf(i.units));
            o.flag("disputed", i.disputed);
            o.integer("minutes", (w.now - i.reported) / 60);
            const bool inBuilding = i.building != kNone;
            o.num("x", inBuilding ? at(w.buildings, i.building).x : n.x, 1);
            o.num("y", inBuilding ? at(w.buildings, i.building).y : n.y, 1);
        });
        list(j.key("agents"), w.movers, [&](const Mover& m) { // compact: kind, x, y, owner, agency, mode
            if (!m.active) return;
            double x, y, h;
            sim.moverPosition(m, x, y, h);
            const Id agency = m.kind == MoverKind::Unit ? at(w.units, m.owner).agency : kNone;
            out += '[' + std::to_string(static_cast<int>(m.kind)) + ',' + std::to_string(std::lround(x)) + ',' +
                   std::to_string(std::lround(y)) + ',' + std::to_string(m.owner) + ',' + std::to_string(agency) + ',' +
                   std::to_string(static_cast<int>(m.mode)) + ']';
        });
        list(j.key("units"), w.units, [&](const Unit& u) {
            if (u.status == UnitStatus::OffDuty) return;
            double x = at(w.nodes, u.node).x, y = at(w.nodes, u.node).y, h;
            if (u.mover != kNone) sim.moverPosition(at(w.movers, u.mover), x, y, h);
            Obj o(out);
            o.integer("id", u.id);
            o.integer("agency", u.agency);
            o.str("callsign", at(w.vehicles, u.vehicle).callsign);
            o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, u.vehicle).kind));
            o.str("status", nameOf(kUnitStatusNames, u.status));
            o.num("x", x, 0);
            o.num("y", y, 0);
        });
        list(j.key("roads"), w.edges, [&](const Edge& e) { // load ratio, condition in percent, closed
            out += '[' + std::to_string(std::lround(100 * std::min(3.0, e.load / e.capacity))) + ',' +
                   std::to_string(std::lround(100 * e.condition)) + ',' + (e.closures ? "1" : "0") + ']';
        });
        list(j.key("damaged_buildings"), w.buildings, [&](const Building& b) {
            if (b.condition >= 0.7) return;
            out += '[' + std::to_string(b.id) + ',' + std::to_string(std::lround(100 * b.condition)) + ']';
        });
        list(j.key("damages"), w.damages, [&](const Damage& d) {
            if (d.stage == RecoveryStage::Reopened) return;
            Obj o(out);
            o.integer("id", d.id);
            o.str("label", d.label);
            o.str("kind", nameOf(kTargetKindNames, d.kind));
            o.integer("stage", static_cast<int>(d.stage));
            o.num("severity", d.severity, 2);
            o.num("progress", d.labour > 0 ? d.done / d.labour : 0, 2);
            o.num("cost", d.cost, 0);
            o.integer("crews", d.crews);
            o.flag("closes_road", d.closesRoad);
            o.flag("priority", d.priority != 0);
            o.integer("days", (w.now - d.reached[0]) / kDay);
            o.str("contractor", d.contractor == kNone ? "" : at(w.contractors, d.contractor).name);
            o.num("x", d.x, 0);
            o.num("y", d.y, 0);
            list(o.key("props"), worksiteProps(d), [&](const auto& p) {
                out += '[';
                appendQuoted(out, p.first);
                out += ',' + std::to_string(p.second) + ']';
            });
        });
        list(j.key("requests"), w.requests, [&](const Request& r) {
            if (!r.open) return;
            Obj o(out);
            o.integer("id", r.id);
            o.integer("agency", r.agency);
            o.str("kind", nameOf(kRequestKindNames, r.kind));
            o.str("text", r.text);
            o.num("amount", r.amount, 0);
            o.integer("days_left", std::max<SimTime>(0, 14 - (w.now - r.created) / kDay));
        });
        const size_t from = w.investigations.size() > 40 ? w.investigations.size() - 40 : 0;
        list(j.key("investigations"), w.investigations, [&](const Investigation& v) {
            if (static_cast<size_t>(v.id) < from &&
                !(v.accountability && !v.open && !v.reviewed && static_cast<size_t>(v.id) + 200 >= w.investigations.size()))
                return;
            Obj o(out);
            o.integer("id", v.id);
            o.integer("agency", v.agency);
            o.str("title", v.title);
            o.str("finding", v.finding);
            o.flag("open", v.open);
            o.flag("accountability", v.accountability);
            o.flag("oversight", v.oversight);
            o.str("lead", v.investigator == kNone ? "" : at(w.people, v.investigator).name);
            o.flag("reviewed", v.reviewed);
            o.num("progress", clamp01(v.progress / v.effort), 2);
        });
        {
            Obj o(j.key("oversight"));
            o.str("name", w.scenario.oversightName);
            o.num("funding", w.oversight.funding, 2);
            o.integer("audits", w.oversight.audits);
            o.integer("cases", w.oversight.cases);
            o.integer("findings", w.oversight.findings);
            list(o.key("recommendations"), w.oversight.recommendations, [&](const Recommendation& r) {
                if (r.status != AdviceStatus::Rejected && w.now - r.issued > 90 * kDay) return;
                Obj q(out);
                q.integer("id", r.id);
                q.integer("agency", r.agency);
                q.str("policy", nameOf(kPolicyNames, r.policy));
                q.num("level", r.level, 2);
                q.str("status", nameOf(kAdviceStatusNames, r.status));
                q.str("why", r.text);
            });
        }
        list(j.key("protocols"), w.protocols, [&](const Protocol& p) {
            if (p.until <= w.now) return;
            Obj o(out);
            o.integer("lead", p.lead);
            o.integer("other", p.other);
            o.str("type", at(w.scenario.incidentTypes, p.type).label);
            o.integer("type_id", p.type);
            o.integer("used", p.used);
            o.integer("days_left", (p.until - w.now) / kDay);
        });
        list(j.key("joint_operations"), w.jointOperations, [&](const JointOperation& p) {
            if (p.complete) return;
            Obj o(out);
            o.integer("a", p.a);
            o.integer("b", p.b);
            o.integer("days_left", (p.ends - w.now) / kDay);
        });
        list(j.key("log"),
             std::vector<LogEntry>(w.log.end() - static_cast<std::ptrdiff_t>(std::min<size_t>(w.log.size(), 120)), w.log.end()),
             [&](const LogEntry& e) {
                 Obj o(out);
                 o.integer("seq", e.seq);
                 o.str("clock", clockText(e.t));
                 o.str("category", nameOf(kLogCategoryNames, e.category));
                 o.integer("level", e.level);
                 o.integer("agency", e.agency);
                 o.str("text", e.text);
             });
        // At most 180 points, always including the latest day.
        const size_t step = w.days.size() / 180 + 1;
        list(j.key("history"), w.days, [&](const DayRecord& d) {
            if ((static_cast<size_t>(d.day) + 1 - w.days.size()) % step != 0 && static_cast<size_t>(d.day) + 1 != w.days.size())
                return;
            out += '[' + std::to_string(d.day);
            for (double v : {d.confidence, d.responseMinutes, static_cast<double>(d.incidents), static_cast<double>(d.openDamage),
                             d.recoveryFunds, static_cast<double>(d.roadsClosed), d.morale}) {
                out += ',';
                appendNumber(out, std::round(v * 1000) / 1000);
            }
            out += ']';
        });
    }
    return out;
}

std::string detailJson(const Simulation& sim, const std::string& kind, Id id) {
    const World& w = sim.w;
    std::string out;
    {
        Obj j(out);
        const auto valid = [&](const auto& v) { return id >= 0 && id < sizeOf(v); };
        if (kind == "official" && valid(w.officials)) {
            const Official& o = at(w.officials, id);
            officialSummary(o, j.key("official"));
            list(j.key("traits"), o.traits, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
            list(j.key("preferences"), o.preferences, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
            j.strings("career", o.career);
            list(j.key("memories"), o.memories, [&](const Memory& m) {
                Obj q(out);
                q.str("clock", clockText(m.t));
                q.str("kind", m.kind);
                q.num("valence", m.valence, 2);
            });
        } else if (kind == "candidates" && valid(w.agencies)) {
            // Internal candidates first, then outsiders who lead nothing at present.
            list(j.key("candidates"), w.officials, [&](const Official& o) {
                if (!o.available) return;
                std::string post;
                for (const auto& ag : w.agencies)
                    for (const auto& p : ag.positions)
                        if (p.holder == o.id) post = p.title + ", " + ag.shortName;
                if (o.agency != id && !post.empty()) return;
                Obj q(out);
                officialSummary(o, q.key("official"));
                q.integer("agency", o.agency);
                q.str("post", post);
            });
        } else if (kind == "agency" && valid(w.agencies)) {
            const Agency& ag = at(w.agencies, id);
            j.str("name", ag.name);
            j.strings("authority", ag.legalAuthority);
            j.strings("limits", ag.legalLimits);
            j.strings("history", ag.history, 24);
            j.num("payroll", ag.spentPayroll, 0);
            j.num("fleet", ag.spentFleet, 0);
            j.num("training", ag.spentTraining, 0);
            j.num("reform", ag.spentReform, 0);
            j.num("welfare", ag.spentWelfare, 0);
            j.num("equipment", ag.spentEquipment, 0);
            j.num("overhead", ag.spentOverhead, 0);
            j.num("oversight", ag.spentOversight, 0);
            j.integer("academy_days", ag.academyDays);
            j.integer("probation_days", ag.probationDays);
            j.integer("retirement_age", ag.retirementAge);
            list(j.key("command"), ag.command, [&](double v) { appendNumber(out, std::round(v * 1000) / 1000); });
            list(j.key("minutes"), ag.ops.minutes, [&](double v) { appendNumber(out, std::round(v)); });
            {
                const OperationsStats& s = ag.ops;
                Obj q(j.key("operations"));
                q.integer("briefings", s.briefings);
                q.integer("breaks", s.breaks);
                q.integer("missed_breaks", s.missedBreaks);
                q.integer("handovers", s.handovers);
                q.integer("missed_handovers", s.missedHandovers);
                q.integer("community_visits", s.community);
                q.integer("reports_due", s.reportsDue);
                q.num("reports_filed", s.reportsFiled, 0);
                q.integer("vehicle_services", s.services);
                q.integer("call_backs", s.callBacks);
                q.integer("applicants", s.applicants);
                q.integer("graduates", s.graduates);
                q.integer("academy_failures", s.academyFailures);
                q.integer("probation_completed", s.confirmed);
                q.integer("released_on_probation", s.released);
                q.integer("performance_reviews", s.reviews);
                q.integer("coached", s.coached);
                q.integer("transfers", s.transfers);
                q.integer("promotions", ag.stats.promoted);
                q.integer("retirements", s.retired);
                q.integer("resignations", s.resigned);
            }
            list(j.key("record"), ag.record, [&](const MonthRecord& r) { // the last two years
                if (r.month + 24 <= static_cast<int>(ag.record.size())) return;
                Obj q(out);
                q.integer("month", r.month);
                q.integer("strength", r.strength);
                q.num("morale", r.morale);
                q.num("skill", r.skill);
                q.num("command", r.command);
                q.num("response_min", r.responseMinutes, 1);
                q.num("backlog", r.backlog, 0);
                q.num("balance", r.balance, 0);
            });
            list(j.key("vehicles"), ag.vehicles, [&](Id v) {
                const Vehicle& c = at(w.vehicles, v);
                Obj q(out);
                q.str("callsign", c.callsign);
                q.str("kind", nameOf(kVehicleKindNames, c.kind));
                q.str("status", nameOf(kVehicleStatusNames, c.status));
                q.num("condition", c.condition, 2);
                q.num("km", c.metres / 1000, 0);
                q.strings("history", c.history, 6);
            });
        } else if (kind == "building" && valid(w.buildings)) {
            const Building& b = at(w.buildings, id);
            j.str("name", b.name);
            j.str("kind", nameOf(kBuildingKindNames, b.kind));
            j.num("condition", b.condition, 2);
            j.integer("occupants", b.occupants);
            j.strings("history", b.history, 12);
        } else if (kind == "civilian" && valid(w.civilians)) {
            const Civilian& c = at(w.civilians, id);
            j.str("state", nameOf(kCivilianStateNames, c.state));
            j.str("mode", nameOf(kTravelModeNames, c.mode));
            j.str("home", at(w.buildings, c.home).name);
            j.str("work", c.work == kNone ? "" : at(w.buildings, c.work).name);
            j.str("destination", c.destination == kNone ? "" : at(w.buildings, c.destination).name);
            j.str("reaction", c.reactionUntil > w.now ? nameOf(kReactionNames, c.reaction) : "none");
            double x = at(w.nodes, c.node).x, y = at(w.nodes, c.node).y, h = 0;
            if (c.mover != kNone) sim.moverPosition(at(w.movers, c.mover), x, y, h);
            j.num("x", x, 1);
            j.num("y", y, 1);
        } else {
            j.str("error", "unknown item");
        }
    }
    return out;
}

} // namespace metro
