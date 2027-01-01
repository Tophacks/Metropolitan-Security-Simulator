// SPDX-License-Identifier: Apache-2.0
#include "World/Identity.h"
#include "Physics/VehicleSweep.h"
#include "Physics/Braking.h"
#include "World/View.h"
#include "Establishment/View.h"
#include "Establishment/Establishment.h"
#include "Institutions/Duties.h"
#include "Intelligence/Cognition.h"
#include "World/JsonView.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace metro {

namespace {

/// What the Director's office can know about an official: no hidden ability is ever sent to a client.
void officialSummary(const Simulation& sim, const Official& o, std::string& out) {
    Obj j(out);
    j.integer("id", o.id);
    j.str("name", o.name);
    j.num("experience", o.experience, 0);
    j.str("relationship", o.directorTrust < 0.25   ? "strained"
                          : o.directorTrust < 0.45 ? "distant"
                          : o.directorTrust < 0.7  ? "professional"
                                                   : "close");
    j.str("demeanour", o.stress > 0.6   ? "under strain"
                       : o.mood < -0.25 ? "discouraged"
                       : o.mood > 0.25  ? "confident"
                                        : "composed");
    est::officialFields(sim, o.id, j);
    j.str("reason", o.lastReason);
}

/// One damaged side of a vehicle: side, windows lost, bodywork lost.
void dent(std::string& out, const Hit& h) {
    out += '[' + std::to_string(h.cell) + ',';
    appendNumber(out, std::round(h.skin * 100) / 100);
    out += ',';
    appendNumber(out, std::round(h.body * 100) / 100);
    out += ']';
}

void officerSummary(const Simulation& sim, const Person& p, std::string& out) {
    const Officer& o = sim.officer(p.id);
    Obj j(out);
    j.integer("id", p.id);
    j.str("name", p.name);
    j.integer("agency", p.agency);
    j.integer("rank", p.rank);
    j.str("status", nameOf(kPersonStatusNames, p.status));
    j.str("mode", nameOf(kDutyModeNames, o.mode));
    j.str("activity", nameOf(kActivityNames, o.activity));
    j.num("experience", p.experience, 0);
    j.num("stress", o.stress, 2);
    j.num("fatigue", p.fatigue, 2);
    j.num("morale", p.morale, 2);
    j.num("health", o.health, 2);
    j.flag("focus", o.focus);
    j.flag("leads", sim.holdsPost(p));
}

/// What the files and colleagues know about an officer. A lapse nobody has noticed is not in here, on purpose.
void officerDetail(const Simulation& sim, const Person& p, Obj& j, std::string& out) {
    const World& w = sim.w;
    const Officer& o = sim.officer(p.id);
    const auto name = [&](Id x) { return x == kNone ? std::string() : at(w.people, x).name; };
    const auto values = [&](const char* key, const auto& names, const auto& from) {
        Obj q(j.key(key));
        for (size_t i = 0; i < from.size(); ++i) q.num(names[i], from[i], 2);
    };
    const auto place = [&](Id d) { return d == kNone ? std::string() : at(w.districts, d).name; };
    officerSummary(sim, p, j.key("officer"));
    j.num("age", p.ageYears, 0);
    j.num("integrity", p.integrity, 2);
    j.num("performance", o.performance, 2);
    j.num("ambition", o.ambition, 2);
    j.num("retire_age", o.retireAge, 0);
    j.num("mood", o.mood, 2);
    j.str("goal", nameOf(kCareerGoalNames, o.goal));
    j.str("supervisor", name(o.supervisor));
    j.integer("commendations", p.commendations);
    j.integer("scenes", o.scenes);
    j.integer("contacts", o.contacts);
    j.integer("reports_filed", o.filed);
    j.integer("reports_due", sizeOf(o.reports));
    values("traits", kTraitNames, o.traits);
    values("craft", kCraftNames, o.craft);
    values("practice", kSituationNames, o.practice);
    list(j.key("plan"), o.plan, [&](Activity a) { appendQuoted(out, nameOf(kActivityNames, a)); });
    if (o.choice != kNone) {
        const auto label = [&](int k) {
            return k == kNone        ? ""
                   : o.choiceAtScene ? nameOf(kApproachNames, static_cast<Approach>(k))
                                     : nameOf(kActivityNames, static_cast<Activity>(k));
        };
        Obj q(j.key("last_choice"));
        q.flag("at_scene", o.choiceAtScene);
        q.str("chosen", label(o.choice));
        q.num("worth", o.choiceWorth);
        q.str("runner_up", label(o.runnerUp));
        q.num("runner_up_worth", o.runnerUpWorth);
    }
    for (const auto& s : w.scenes) {
        if (s.lead != p.id) continue; // the officer's own estimate, not the facts
        const Incident& inc = at(w.incidents, s.incident);
        Obj q(j.key("scene"));
        q.str("situation", nameOf(kSituationNames, sim.situationOf(inc)));
        q.str("approach", nameOf(kApproachNames, s.approach));
        q.num("believed_severity", s.belief, 2);
        q.num("doubt", s.doubt, 2);
        q.num("tension", s.tension, 2);
        q.integer("assistance_requests", s.requests);
        break;
    }
    list(j.key("relationships"), o.bonds, [&](const Bond& b) {
        Obj q(out);
        q.integer("id", b.other);
        q.str("name", name(b.other));
        q.num("trust", b.trust, 2);
        q.flag("supervisor", b.other == o.supervisor);
    });
    list(j.key("memories"), o.memories, [&](const Episode& e) {
        if (e.kind == MemoryKind::Mistake) return; // private until it comes to light
        const bool resident = e.kind == MemoryKind::Thanked || e.kind == MemoryKind::Rebuffed;
        Obj q(out);
        q.str("clock", clockText(e.t));
        q.str("kind", nameOf(kMemoryKindNames, e.kind));
        q.num("valence", e.valence, 2);
        q.str("who", resident ? "a resident" : name(e.other));
        q.str("where", place(e.district));
    });
    list(j.key("conduct"), w.conduct, [&](const Conduct& c) {
        if (c.person != p.id || !c.known) return;
        const bool pending = c.closed == 0;
        Obj q(out);
        q.str("clock", clockText(c.t));
        q.str("kind", c.kind == ConductKind::UnfoundedComplaint || pending ? "complaint" : nameOf(kConductKindNames, c.kind));
        q.str("result", pending ? "under investigation" : !c.upheld ? "not upheld" : nameOf(kSanctionNames, c.sanction));
        q.flag("self_reported", c.selfReported);
    });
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
        sim.moverPosition(m, a.x, a.y, a.heading, &a.z);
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

double hitRepaired(const Simulation& sim, const Damage& d, size_t hit) {
    if (d.labour <= 0) return 0;
    const double clearance = sim.w.scenario.damageModel.clearanceShare;
    const double built = (d.done / d.labour - clearance) / (1 - clearance);
    return clamp01(built * static_cast<double>(d.hits.size()) - static_cast<double>(hit));
}

double debrisLeft(const Simulation& sim, const Damage& d) {
    if (d.stage == RecoveryStage::Reopened) return 0;
    const double clearance = sim.w.scenario.damageModel.clearanceShare;
    if (d.labour <= 0 || clearance <= 0) return d.done > 0 ? 0 : 1;
    return clamp01(1 - d.done / d.labour / clearance);
}

FireView fireAt(const Simulation& sim, const Damage& d) {
    if (d.stage == RecoveryStage::Reopened) return {};
    const DamageModelDef& m = sim.w.scenario.damageModel;
    const double hour = static_cast<double>(kHour);
    const bool wreck = d.kind == TargetKind::Vehicle && d.severity > 0.6; // a badly damaged engine smokes for a while
    if (d.cause != DamageCause::Fire && !wreck) return {};
    const SimTime start = d.reached[0];
    SimTime out = start + static_cast<SimTime>((wreck ? 0.5 : m.burnHours * d.severity) * hour);
    if (d.cause == DamageCause::Fire && d.incident != kNone) {
        const Incident& inc = at(sim.w.incidents, d.incident);
        out = inc.closed ? inc.closed : sim.w.now + 1; // it burns until the crews have dealt with it
    }
    if (d.cause == DamageCause::Fire)
        for (const auto& scene : sim.w.emergency.scenes) // crews work on it: it burns as hot as they have left it
            if (scene.incident == d.incident && scene.kind == SceneKind::Fire && scene.peak > 0) {
                if (scene.heat > 0) return {0.15 + 0.85 * scene.heat, 0.35 + 0.65 * scene.heat};
                out = std::min(out, scene.since);
            }
    if (sim.w.now < out) return {d.cause == DamageCause::Fire ? 0.3 + 0.7 * d.severity : 0, 0.4 + 0.6 * d.severity};
    const double span = std::max(0.1, (wreck ? 3 : m.smoulderHours) * d.severity) * hour;
    return {0, 0.7 * d.severity * clamp01(1 - static_cast<double>(sim.w.now - out) / span)};
}

SiteView siteView(const Simulation& sim, Id id) {
    const World& w = sim.w;
    const Damage& d = at(w.damages, id);
    const DamageModelDef& m = w.scenario.damageModel;
    SiteView v;
    v.damage = id;
    v.x = d.x;
    v.y = d.y;
    v.debris = debrisLeft(sim, d);
    v.effects = fireAt(sim, d);
    v.props = worksiteProps(d);
    if (d.hits.empty()) return v;

    const physics::Material body = sim.materialOf(d.kind, d.target);
    std::vector<physics::DebrisSource> sources;
    // Pieces depend on the record and the cell alone, so later damage adds pieces without moving those already there.
    const auto source = [&](const Hit& h, double x, double y, double z, double nx, double ny, double width, double size) {
        for (const bool pane : {true, false}) {
            const physics::Material material = pane ? physics::Material::Glass : body;
            if (pane && (d.kind == TargetKind::Road || d.kind == TargetKind::Prop)) continue;
            const double lost = pane ? h.skin : h.body, shed = m.materials.of[idx(material)].shed;
            const int pieces = static_cast<int>(std::ceil(shed * lost - 0.15));
            if (pieces <= 0) continue;
            const uint64_t seed =
                (static_cast<uint64_t>(id) * 1024 + static_cast<uint64_t>(h.cell) * 2 + pane) * 0x9E3779B97F4A7C15ull;
            sources.push_back({material, x, y, z, nx, ny, width, pane ? 0.3 : size, pieces, seed});
        }
    };
    if (d.kind == TargetKind::Building) {
        const Building& b = at(w.buildings, d.target);
        const physics::Facade f = sim.facade(b);
        const double height = b.floors * kStorey;
        v.z = b.z;
        constexpr double kNormal[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        for (size_t i = 0; i < d.hits.size(); ++i) {
            const Hit& h = d.hits[i];
            const physics::Panel p = physics::panelOf(f, h.cell);
            const double cx = b.heading == 0 ? 1 : std::cos(b.heading), sx = b.heading == 0 ? 0 : std::sin(b.heading);
            const double nx = kNormal[p.side][0] * cx - kNormal[p.side][1] * sx,
                         ny = kNormal[p.side][0] * sx + kNormal[p.side][1] * cx, length = p.side % 2 ? b.depth : b.width;
            // Along the ring the wall runs to the left of its outward normal.
            const double along = ((p.u0 + p.u1) / 2 - 0.5) * length, out = (p.side % 2 ? b.width : b.depth) / 2;
            CellView c;
            c.cell = h.cell;
            c.panel = p;
            c.x = b.x + nx * out - ny * along;
            c.y = b.y + ny * out + nx * along;
            c.z = (p.v0 + p.v1) / 2 * height;
            c.width = (p.u1 - p.u0) * length;
            c.height = (p.v1 - p.v0) * height;
            c.heading = std::atan2(ny, nx);
            c.skin = h.skin;
            c.body = h.body;
            c.repaired = hitRepaired(sim, d, i);
            v.cells.push_back(c);
            source(h, c.x, c.y, c.z, nx, ny, c.width, 0.9);
        }
    } else if (d.kind == TargetKind::Vehicle) {
        double heading; // wherever the vehicle itself is
        sim.vehiclePosition(at(w.vehicles, d.target), v.x, v.y, heading, &v.z);
        for (size_t i = 0; i < d.hits.size(); ++i) {
            CellView c;
            c.cell = d.hits[i].cell;
            c.skin = d.hits[i].skin;
            c.body = d.hits[i].body;
            c.repaired = hitRepaired(sim, d, i);
            v.cells.push_back(c);
        }
    } else {
        const Edge& e = at(w.edges, d.target);
        for (size_t i = 0; i < d.hits.size(); ++i) {
            const Hit& h = d.hits[i];
            const bool prop = d.kind == TargetKind::Prop;
            const StreetPoint p = prop ? propPlace(w, e, h.cell) : roadCell(w, e, h.cell);
            CellView c;
            c.cell = h.cell;
            c.x = p.x;
            c.y = p.y;
            c.heading = p.heading;
            c.width = prop ? 1 : e.length / physics::kRoadGrid.around;
            c.height = prop ? 1 : roadWidth(e) / 2;
            v.z = p.z;
            c.skin = h.skin;
            c.body = h.body;
            c.repaired = hitRepaired(sim, d, i);
            v.cells.push_back(c);
            source(h, c.x, c.y, 0, 0, 0, prop ? 1.5 : std::min(4.0, c.height), prop ? 0.3 : 0.5);
        }
    }
    v.pieces = physics::settleDebris(sources, m.debrisPerSite);
    v.pieces.resize(static_cast<size_t>(std::ceil(v.debris * static_cast<double>(v.pieces.size()) - 1e-9)));
    return v;
}

int cellNear(const Simulation& sim, TargetKind kind, Id target, double x, double y, double z) {
    const World& w = sim.w;
    if (target < 0) return kNone;
    if (kind == TargetKind::Building && target < sizeOf(w.buildings)) {
        const Building& b = at(w.buildings, target);
        const physics::Facade f = sim.facade(b);
        const double cx = b.heading == 0 ? 1 : std::cos(b.heading), sx = b.heading == 0 ? 0 : std::sin(b.heading);
        const double dx = ((x - b.x) * cx + (y - b.y) * sx) / b.width,
                     dy = ((y - b.y) * cx - (x - b.x) * sx) / b.depth; // -0.5..0.5 inside the building
        const int side = std::abs(dx) > std::abs(dy) ? (dx > 0 ? 1 : 3) : dy > 0 ? 2 : 0;
        const double u = side == 0 ? dx : side == 1 ? dy : side == 2 ? -dx : -dy;
        int first = 0, count = 1;
        physics::columnsOf(f, side, first, count);
        const auto slot = [](double share, int n) { return std::clamp(static_cast<int>(std::floor(share * n)), 0, n - 1); };
        return slot(z / (b.floors * kStorey), f.levels) * f.grid().around + first + slot(u + 0.5, count);
    }
    if ((kind != TargetKind::Road && kind != TargetKind::Prop) || target >= sizeOf(w.edges)) return kNone;
    const Edge& e = at(w.edges, target);
    const int cells = sim.cellsOf(kind, target);
    int best = kNone;
    double nearest = 0;
    for (int c = 0; c < cells; ++c) {
        if (kind == TargetKind::Prop && !hasProp(e, c)) continue;
        const StreetPoint p = kind == TargetKind::Prop ? propPlace(w, e, c) : roadCell(w, e, c);
        const double away = std::hypot(p.x - x, p.y - y);
        if (best == kNone || away < nearest) best = c, nearest = away;
    }
    return best;
}

std::vector<SiteView> visibleSites(const Simulation& sim, double x, double y, const SiteBudget& budget) {
    std::vector<std::pair<double, Id>> order;
    for (const auto& d : sim.w.damages) {
        if (d.stage == RecoveryStage::Reopened) continue;
        if (const double away = std::hypot(d.x - x, d.y - y); away <= budget.radius) order.push_back({away, d.id});
    }
    std::sort(order.begin(), order.end());
    std::vector<SiteView> out;
    int pieces = 0;
    for (const auto& [away, id] : order) {
        if (static_cast<int>(out.size()) >= budget.maxSites) break;
        SiteView v = siteView(sim, id);
        v.pieces.resize(std::min(v.pieces.size(), static_cast<size_t>(std::max(0, budget.maxPieces - pieces))));
        pieces += static_cast<int>(v.pieces.size());
        out.push_back(std::move(v));
    }
    return out;
}

std::string sitesJson(const Simulation& sim, double x, double y, const SiteBudget& budget) {
    const World& w = sim.w;
    std::string out;
    const auto row = [&](std::initializer_list<double> values, double scale) {
        out += '[';
        bool first = true;
        for (double v : values) {
            if (!first) out += ',';
            first = false;
            appendNumber(out, std::round(v * scale) / scale + 0.0);
        }
        out += ']';
    };
    list(out, visibleSites(sim, x, y, budget), [&](const SiteView& v) {
        const Damage& d = at(w.damages, v.damage);
        Obj o(out);
        o.integer("id", d.id);
        o.str("kind", nameOf(kTargetKindNames, d.kind));
        o.integer("target", d.target);
        o.str("label", d.label);
        o.integer("stage", static_cast<int>(d.stage));
        o.num("severity", d.severity);
        o.str("cause", nameOf(kDamageCauseNames, d.cause));
        o.str("material", physics::kMaterialNames[idx(sim.materialOf(d.kind, d.target))]);
        if (d.kind == TargetKind::Vehicle) o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, d.target).kind));
        o.num("x", v.x, 2);
        o.num("y", v.y, 2);
        if (v.z != 0) o.num("z", v.z, 2);
        o.num("debris", v.debris);
        o.num("fire", v.effects.fire);
        o.num("smoke", v.effects.smoke);
        // cell, side, u0, u1, v0, v1, x, y, z, width, height, heading, windows lost, wall lost, repaired
        list(o.key("cells"), v.cells, [&](const CellView& c) {
            const physics::Panel& p = c.panel;
            row({static_cast<double>(c.cell), static_cast<double>(p.side), p.u0, p.u1, p.v0, p.v1, c.x, c.y, c.z, c.width,
                 c.height, c.heading, c.skin, c.body, c.repaired},
                1000);
        });
        // material, size, start x y z, rest x y z, yaw, tilt, seconds
        list(o.key("pieces"), v.pieces, [&](const physics::Piece& p) {
            row({static_cast<double>(p.material), p.size, p.x0, p.y0, p.z0, p.x, p.y, p.z, p.yaw, p.tilt, p.seconds}, 100);
        });
        list(o.key("props"), v.props, [&](const auto& p) {
            out += '[';
            appendQuoted(out, p.first);
            out += ',' + std::to_string(p.second) + ']';
        });
    });
    return out;
}

std::vector<std::pair<std::string, int>> worksiteProps(const Damage& d) {
    std::vector<std::pair<std::string, int>> p;
    if (d.stage == RecoveryStage::Reopened || d.stage == RecoveryStage::Occurred) return p;
    if (d.kind == TargetKind::Vehicle) {
        if (d.stage == RecoveryStage::Recorded) p.push_back({"tow_truck", 1});
        return p;
    }
    bool structural = d.hits.empty();
    for (const Hit& h : d.hits) structural |= h.body >= 0.04;
    if (d.closesRoad || d.cordon != kNone || d.severity > 0.3) p.push_back({"barrier", 2 + static_cast<int>(d.severity * 6)});
    if (d.stage < RecoveryStage::Reconstructing && d.done <= 0) return p;
    // Scaffolding stays on an unfinished site; people and machines are there only on days with work.
    if (d.kind == TargetKind::Building && structural) p.push_back({"scaffold", 2 + static_cast<int>(d.severity * 8)});
    if (d.stage != RecoveryStage::Reconstructing || d.stall != StallReason::None) return p;
    p.push_back({"construction_worker", std::max(2, d.crews * 3)});
    p.push_back({d.kind == TargetKind::Prop || !structural ? "repair_van" : "dump_truck", std::max(1, d.crews / 2)});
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
        if (!w.scenario.map.empty()) j.str("map", w.scenario.map);
        j.str("physics", physics::vehicleSweepBackend());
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
            if (e.points.empty()) return;
            o.flag("one_way", e.oneWay());
            o.integer("from", e.from);
            o.integer("to", e.to);
            list(o.key("axis"), e.axis, [&](int n) { out += std::to_string(n); });
            list(o.key("lanes"), e.lanes, [&](int n) { out += std::to_string(n); });
            list(o.key("course"), e.course, [&](double v) { appendNumber(out, v); });
        });
        list(j.key("traffic_signals"), w.nodes, [&](const Node& n) {
            const Id id = static_cast<Id>(&n - w.nodes.data());
            if (!signalised(w, id)) return;
            Obj o(out);
            o.integer("node", id);
            o.num("x", n.x, 1);
            o.num("y", n.y, 1);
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
            if (b.street != kNone) o.num("h", b.heading), o.num("z", b.z, 2), o.integer("model", b.model);
            const Point2 door = sim.doorOf(b);
            o.num("door_x", door.x, 1);
            o.num("door_y", door.y, 1);
        });
        // Marked parking spaces in the open: x, y, heading, kind.
        list(j.key("spaces"), sim.parking().spaces, [&](const Space& s) {
            if (s.level < 0 || s.kind == SpaceKind::EngineBay || s.kind == SpaceKind::Roadside) return;
            out += '[';
            for (double v : {s.x, s.y, s.heading}) appendNumber(out, std::round(v * 100) / 100 + 0.0), out += ',';
            out += std::to_string(static_cast<int>(s.kind));
            if (s.z != 0) out += ',', appendNumber(out, std::round(s.z * 100) / 100);
            out += ']';
        });
        // Street furniture: road, slot, x, y, heading. The slot names the model.
        list(j.key("prop_slots"), kPropSlots, [&](const PropSlot& s) { appendQuoted(out, s.asset); });
        j.key("props") += '[';
        bool first = true;
        for (Id e = 0; e < sizeOf(w.edges); ++e)
            for (int s = 0; at(w.edges, e).points.empty() && s < kPropSlotCount;
                 ++s) { // an asset pack shows an imported map's own
                const Edge& road = at(w.edges, e);
                if (!hasProp(road, s)) continue;
                const StreetPoint p = propPlace(w, road, s);
                out += (first ? "[" : ",[") + std::to_string(e) + ',' + std::to_string(s);
                first = false;
                for (double v : {p.x, p.y, p.heading}) out += ',', appendNumber(out, std::round(v * 100) / 100 + 0.0);
                out += ']';
            }
        out += ']';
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
        list(j.key("legislation"), w.scenario.legislation, [&](const ActDef& act) {
            Obj o(out);
            o.str("key", act.key);
            o.str("title", act.title);
            o.integer("version", act.version);
            list(o.key("sections"), act.sections, [&](const SectionDef& s) {
                Obj q(out);
                q.str("id", s.id);
                q.str("title", s.title);
                q.str("text", s.text);
                q.num("value", s.value, 2);
            });
        });
        const auto names = [&](const char* key, const auto& table) {
            list(j.key(key), table, [&](const char* s) { appendQuoted(out, s); });
        };
        names("policies", kPolicyNames);
        names("priorities", kPriorityNames);
        names("measures", est::kMeasureNames);
        names("reforms", kReformNames);
        names("branches", kBranchNames);
        names("duties", kDutyNames);
        names("options", kOptionNames);
        names("stages", kRecoveryStageNames);
        names("activities", kActivityNames);
        names("approaches", kApproachNames);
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

namespace {
const Case* fileOf(const World& w, Id incident) {
    for (const auto& f : w.society.cases)
        if (f.incident == incident) return &f;
    return nullptr;
}
} // namespace

/// Scenes and searches that go on, also when the incident itself is over. Only what the services know: not where somebody is who
/// is being looked for, how many are trapped but not found, or which report was wrong.
static void emergencySection(const Simulation& sim, Obj& j, std::string& out) {
    const World& w = sim.w;
    const EmergencyState& e = w.emergency;
    std::vector<const ControlledScene*> open;
    for (const auto& s : e.scenes)
        if (s.stage != SceneStage::Over || w.now - s.over < 6 * kHour) open.push_back(&s);
    list(j.key("scenes"), open, [&](const ControlledScene* s) {
        Obj o(out);
        o.integer("incident", s->incident);
        o.str("kind", kSceneKindNames[idx(s->kind)]);
        o.str("stage", kSceneStageNames[idx(s->stage)]);
        o.num("x", s->x, 1), o.num("y", s->y, 1);
        o.num("z", sim.streetSpot(s->edge, (s->low + s->high) / 2, 0).z, 1);
        o.str("street", at(w.edges, s->edge).name);
        o.flag("closed", s->closed), o.flag("secured", s->secured);
        if (s->heat > 0) o.num("heat", s->heat, 2);
        int recorded = 0, found = 0, freed = 0;
        for (const auto& f : s->findings) recorded += f.recorded;
        for (const auto& k : e.trapped)
            if (k.incident == s->incident) found += k.found > 0, freed += k.freed > 0;
        o.integer("recorded", recorded), o.integer("trapped_found", found), o.integer("freed", freed);
        o.integer("since", s->t), o.num("cost", s->cost, 0);
        list(o.key("services"), s->services, [&](const SceneService& k) {
            Obj q(out);
            q.integer("agency", k.agency), q.str("role", kRoleLabels[idx(k.role)]), q.integer("crews", k.crews);
            if (k.leader != kNone) q.str("leader", at(w.people, k.leader).name);
        });
        list(o.key("notes"), s->notes, [&](const SceneNote& n) {
            Obj q(out);
            q.integer("t", n.t), q.str("text", n.text);
        });
    });
    std::vector<const SearchEffort*> sought;
    for (const auto& s : e.searches)
        if (!s.sectors.empty() && (s.stage == SearchStage::Active || w.now - s.ended < 6 * kHour)) sought.push_back(&s);
    list(j.key("searches"), sought, [&](const SearchEffort* s) {
        Obj o(out);
        o.integer("incident", s->incident);
        o.str("kind", kSearchKindNames[idx(s->kind)]);
        o.str("stage", kSearchStageNames[idx(s->stage)]);
        o.num("x", s->x, 1), o.num("y", s->y, 1), o.num("reach", s->reach, 0);
        o.integer("since", s->t), o.num("crew_hours", s->unitMinutes / 60, 1);
        int searched = 0;
        for (const auto& k : s->sectors) searched += k.passes > 0;
        o.integer("streets", sizeOf(s->sectors)), o.integer("searched", searched);
        list(o.key("clues"), s->clues, [&](const SearchClue& c) {
            Obj q(out);
            q.integer("t", c.t), q.str("text", c.text);
        });
    });
    Obj t(j.key("emergency_stats"));
    const EmergencyStats& k = e.stats;
    t.integer("crashes", k.crashes), t.integer("breakdowns", k.breakdowns), t.integer("scenes", k.scenes);
    t.integer("reopened", k.reopened), t.integer("unattended", k.unattended), t.integer("recorded", k.recorded);
    t.integer("lost", k.lost), t.integer("freed", k.freed), t.integer("searches", k.searches), t.integer("found", k.found);
    t.integer("returned", k.returned), t.integer("suspended", k.suspended), t.integer("made_way", k.yields);
}

std::string stateJson(const Simulation& sim) {
    const World& w = sim.w;
    std::string out;
    {
        Obj j(out);
        j.integer("now", w.now);
        j.str("clock", clockText(w.now));
        j.str("weather", nameOf(kWeatherNames, w.weather));
        if (w.society.enabled) j.str("profile", nameOf(kProfileNames, w.scenario.tuning.profile));
        if (w.campaign.on) j.key("campaign") += campaignJson(sim);
        if (w.tasking.enabled) j.key("tasking") += taskingJson(sim);
        if (w.aviation.enabled) j.key("aviation") += aviationJson(sim);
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
        list(j.key("traffic_signals"), w.nodes, [&](const Node& n) {
            const Id id = static_cast<Id>(&n - w.nodes.data());
            if (!signalised(w, id)) return;
            Obj o(out);
            o.integer("node", id);
            const int green = nextSignalGreen(id, 0, w.now) == w.now ? 0 : nextSignalGreen(id, 1, w.now) == w.now ? 1 : -1;
            o.integer("green_axis", green);
        });
        j.flag("individual_officers", sim.minds());
        list(j.key("followed"), w.people, [&](const Person& p) {
            if (sim.minds() && sim.officer(p.id).focus) officerSummary(sim, p, out);
        });
        list(j.key("priorities"), w.priorities, [&](double v) { appendNumber(out, v); });
        list(j.key("trips"), w.tripsByMode, [&](int64_t v) { out += std::to_string(v); });

        std::array<int, idx(CivilianState::Count)> states{};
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
            if (const VehicleKind k = sim.helicopterFor(ag); w.society.enabled && k != VehicleKind::Count)
                o.str("helicopter", nameOf(kVehicleKindNames, k)); // which one it could have
            o.integer("strength", sim.headcount(ag));
            o.integer("authorised", ag.authorisedStrength);
            int duty = 0, training = 0, injured = 0, out_ = 0;
            for (const auto& p : w.people)
                if (p.agency == ag.id)
                    duty += p.onDuty && p.status == PersonStatus::Active, training += p.status == PersonStatus::Training,
                        injured += p.status == PersonStatus::Injured;
            for (Id v : ag.vehicles)
                out_ += at(w.vehicles, v).status == VehicleStatus::AwaitingRepair ||
                        at(w.vehicles, v).status == VehicleStatus::InRepair;
            o.str("tier", nameOf(kAgencyTierNames, ag.tier));
            o.flag("minister_managed", est::ministerManaged(ag));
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
            o.integer("injured", injured);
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
                    officialSummary(sim, at(w.officials, p.holder), out);
            });
        });
        if (w.regional.enabled) {
            const RegionalBrief& b = w.regional.brief;
            Obj r(j.key("regional_brief"));
            r.integer("at", b.at);
            r.integer("reported", b.reported);
            r.integer("serious", b.serious);
            r.integer("uncertain", b.uncertain);
            r.integer("inquiries", b.inquiries);
            r.integer("linked_findings", b.linkedFindings);
        }
        if (w.society.enabled) { // what the authorities know: reports, files, arrests and assessments, never who really did it
            const Society& y = w.society;
            const SocietyStats& t = y.stats;
            Obj s(j.key("public_safety"));
            int open = 0, authorised = 0, held = 0, remanded = 0, waiting = 0, cared = 0, dead = 0;
            for (const auto& c : y.cases) open += c.stage == CaseStage::Open, authorised += c.stage == CaseStage::WarrantSought;
            for (const auto& c : y.custody) held += c.stage == CustodyStage::Held, remanded += c.stage == CustodyStage::Remanded;
            for (const auto& p : y.patients)
                if (p.incident != kNone && at(w.incidents, p.incident).status != IncidentStatus::Undetected)
                    waiting += p.stage < CareStage::Treating,
                        cared += p.stage >= CareStage::Treating && p.stage < CareStage::Over;
            for (const auto& c : w.civilians) dead += c.state == CivilianState::Deceased;
            for (const auto& [name, value] :
                 std::initializer_list<std::pair<const char*, int>>{{"reported", t.reported},
                                                                    {"files", sizeOf(y.cases)},
                                                                    {"files_open", open},
                                                                    {"authorised", authorised},
                                                                    {"charged", t.charged},
                                                                    {"unsolved", t.unsolved},
                                                                    {"arrests", t.arrests},
                                                                    {"escaped", t.escaped},
                                                                    {"cleared", t.wrongful},
                                                                    {"held", held},
                                                                    {"remanded", remanded},
                                                                    {"force_used", t.forceUsed},
                                                                    {"complaints", t.complaints},
                                                                    {"inquiries_closed", t.reviewed},
                                                                    {"inquiries_upheld", t.upheld},
                                                                    {"inquiries_unresolved", t.unresolved},
                                                                    {"inquiries_grave", t.faulted},
                                                                    {"inquiries_overturned", t.overturned},
                                                                    {"evacuated", t.evacuated},
                                                                    {"overcome_by_smoke", t.overcome},
                                                                    {"leadership_reviews", t.leadership},
                                                                    {"standoffs", t.standoffs},
                                                                    {"gave_up", t.yielded},
                                                                    {"mistaken_threats", t.mistaken},
                                                                    {"defensive_force", t.defended},
                                                                    {"withdrawals", t.withdrew},
                                                                    {"distant_attacks", t.distant},
                                                                    {"coordinated", t.coordinated},
                                                                    {"orders", t.orders},
                                                                    {"false_reports", t.falseReports},
                                                                    {"homicides", t.homicides},
                                                                    {"contradictions", t.contradictions},
                                                                    {"waiting_for_care", waiting},
                                                                    {"in_care", cared},
                                                                    {"admitted", t.admitted},
                                                                    {"moved_away", t.movedAway},
                                                                    {"deaths", dead}})
                s.integer(name, value);
            // Threats to the state and serious organised crime, as far as they are known and for what they are taken.
            std::vector<const Offence*> threats;
            for (size_t i = y.offences.size(); i-- > 0 && threats.size() < 12;) {
                const Offence& o = y.offences[i];
                const bool strategic = o.kind > OffenceKind::Disorder || o.kind == OffenceKind::Smuggling ||
                                       o.kind == OffenceKind::Surveillance || o.fatal;
                if (strategic && o.incident != kNone && at(w.incidents, o.incident).status != IncidentStatus::Undetected &&
                    (o.kind != OffenceKind::Sabotage || fileOf(w, o.incident)))
                    threats.push_back(&o);
            }
            list(s.key("threats"), threats, [&](const Offence* q) {
                const Case* f = fileOf(w, q->incident);
                Obj o(out);
                o.str("kind", q->fatal ? "homicide" : nameOf(kOffenceNames, q->kind));
                o.integer("district", q->district);
                o.integer("at", at(w.incidents, q->incident).reported);
                o.integer("agency", f && f->agency != kNone ? f->agency : at(w.incidents, q->incident).lead);
                if (f && f->partner != kNone) o.integer("partner", f->partner);
                o.str("state", f ? nameOf(kCaseStageNames, f->stage) : "no_case");
            });
            std::vector<const Disruption*> out_;
            for (const auto& d : y.disruptions)
                if (d.until > w.now) out_.push_back(&d);
            list(s.key("disruptions"), out_, [&](const Disruption* d) {
                Obj o(out);
                o.integer("agency", d->agency);
                o.integer("hours", (w.now - d->from) / kHour);
            });
            list(s.key("assemblies"), y.assemblies, [&](const Assembly& a) {
                if (a.phase == AssemblyPhase::Over || at(w.incidents, a.incident).status == IncidentStatus::Undetected) return;
                Obj o(out);
                o.integer("incident", a.incident);
                o.str("cause", nameOf(kCauseLabels, a.cause));
                o.str("phase", nameOf(kAssemblyPhaseNames, a.phase));
                o.integer("district", a.district);
                int here = 0;
                for (const auto& m : a.members) here += m.presence == Presence::Here;
                o.integer("people", (here + 5) / 10 * 10); // an estimate from the ground
                o.flag("disorder", a.reported && a.disorder);
            });
            // Grave decisions on file: what the officer reported to have perceived, what came of it, and the finding.
            std::vector<const Decision*> grave;
            for (auto d = y.decisions.rbegin(); d != y.decisions.rend() && grave.size() < 12; ++d)
                if (d->review) grave.push_back(&*d);
            list(s.key("decisions"), grave, [&](const Decision* d) {
                const Person& p = at(w.people, d->officer);
                Obj o(out);
                o.integer("at", d->t);
                o.str("officer", p.name);
                o.integer("agency", p.agency);
                o.integer("incident", d->incident);
                o.str("response", nameOf(kResponseNames, d->response));
                o.num("weapon_believed", d->armed, 2);
                o.num("danger_reported", d->stated, 2);
                o.integer("bystanders", d->bystanders);
                o.integer("colleagues", d->colleagues);
                o.str("outcome", d->outcome);
                o.str("finding", d->finding);
            });
            // Fights between groups as far as the police have heard of them. How the groups stand to each other nobody has been
            // told.
            std::vector<const Clash*> fights;
            for (auto k = y.clashes.rbegin(); k != y.clashes.rend() && fights.size() < 8; ++k)
                if (k->incident != kNone) fights.push_back(&*k);
            list(s.key("clashes"), fights, [&](const Clash* k) {
                Obj o(out);
                o.integer("id", clashKey(k->id));
                o.integer("at", k->called);
                o.integer("district", k->district);
                o.integer("people", static_cast<int64_t>(k->fighters.size()));
                o.integer("hurt", k->hurtA + k->hurtB);
                o.flag("shots", std::any_of(y.discharges.begin(), y.discharges.end(),
                                            [&](const Discharge& d) { return d.contact == clashKey(k->id); }));
                o.str("outcome", k->stage == ClashStage::Over ? k->outcome : "");
            });
            if (!y.supports.empty()) { // specialists who were asked for, the newest first
                std::vector<const Support*> asked;
                for (auto k = y.supports.rbegin(); k != y.supports.rend() && asked.size() < 10; ++k) asked.push_back(&*k);
                list(s.key("specialists"), asked, [&](const Support* k) {
                    Obj o(out);
                    o.integer("id", k->id);
                    o.str("kind", kSpecialismNames[static_cast<size_t>(k->kind)]);
                    o.str("stage", kSupportStageNames[static_cast<size_t>(k->stage)]);
                    o.integer("incident", k->incident);
                    o.integer("asked", k->asked);
                    o.integer("agency", k->agency);
                    o.integer("minutes", k->arrived ? (k->arrived - k->asked + 30) / kMinute : -1);
                    if (const Id v = k->unit == kNone ? kNone : at(w.units, k->unit).vehicle;
                        v != kNone) // back at the station it has none
                        o.str("unit", at(w.vehicles, v).callsign);
                    o.str("outcome", k->outcome);
                });
            }
            // Every use of a firearm by the police, and what was found about it.
            std::vector<const Discharge*> shots;
            for (auto k = y.discharges.rbegin(); k != y.discharges.rend() && shots.size() < 12; ++k)
                if (k->who % 4 == 2 && (shots.empty() || shots.back()->contact != k->contact || shots.back()->who != k->who))
                    shots.push_back(&*k);
            s.integer("shots_by_police",
                      std::count_if(y.discharges.begin(), y.discharges.end(), [](const Discharge& d) { return d.who % 4 == 2; }));
            list(s.key("firearm_uses"), shots, [&](const Discharge* k) {
                const Person& p = at(w.people, static_cast<Id>(k->who / 4));
                int fired = 0, hits = 0;
                bool stray = false;
                for (const auto& d : y.discharges)
                    if (d.contact == k->contact && d.who == k->who) ++fired, hits += d.hit, stray |= d.struck > 0;
                Obj o(out);
                o.integer("at", k->t);
                o.str("officer", p.name);
                o.integer("agency", p.agency);
                o.integer("fired", fired);
                o.integer("hits", hits);
                o.flag("bystander", stray);
                if (k->inquiry != kNone) {
                    const Inquiry& q = at(y.inquiries, k->inquiry);
                    o.str("review", q.closed ? nameOf(kNatureNames, q.finding) : "open");
                } else {
                    o.str("review", "pending");
                }
            });
            // Encounters that became dangerous, second by second as cameras and witnesses saw them.
            std::vector<const PoliceContact*> met;
            for (auto k = y.contacts.rbegin(); k != y.contacts.rend() && met.size() < 8; ++k)
                if (k->standoff) met.push_back(&*k);
            list(s.key("encounters"), met, [&](const PoliceContact* k) {
                static constexpr const char* team[] = {"none", "refused", "on_the_way", "arrived", "went_forward"};
                Obj o(out);
                o.integer("id", k->id);
                o.integer("at", k->started);
                o.integer("agency", at(w.units, k->unit).agency);
                o.integer("district", at(w.incidents, k->incident).district);
                o.str("team", team[idx(k->teamStage)]);
                o.str("outcome", k->stage == ContactStage::Over ? k->outcome : "");
                // What came of it, so that the record of an encounter leads to its shots, its casualties and its inquiry.
                o.flag("inside", k->building != kNone);
                o.integer("rounds", std::count_if(y.discharges.begin(), y.discharges.end(),
                                                  [&](const Discharge& d) { return d.contact == k->id; }));
                std::set<int64_t> down;
                for (const auto& m : y.moments)
                    if (m.contact == k->id && (m.kind == MomentKind::Fall || m.kind == MomentKind::Wounded)) down.insert(m.who);
                const auto officers = std::count_if(down.begin(), down.end(), [](int64_t who) { return who % 4 == 2; });
                o.integer("officers_hurt", officers);
                o.integer("people_hurt", sizeOf(down) - officers);
                list(o.key("inquiries"), y.inquiries, [&](const Inquiry& q) {
                    if (q.contact != k->id) return;
                    Obj n(out);
                    n.str("about", nameOf(kAboutNames, q.about));
                    n.str("finding", q.closed ? nameOf(kNatureNames, q.finding) : "open");
                });
                std::vector<const Moment*> course;
                for (const auto& m : y.moments)
                    if (m.contact == k->id && (course.empty() || m.kind != course.back()->kind || m.kind != MomentKind::Grapple))
                        course.push_back(&m);
                if (course.size() > 24) course.erase(course.begin() + 12, course.end() - 12);
                list(o.key("moments"), course, [&](const Moment* m) {
                    Obj n(out);
                    n.integer("t", m->t);
                    n.str("kind", kMomentNames[idx(m->kind)]);
                    n.integer("who", m->who);
                    n.flag("effect", m->effect);
                    if (!m->tool.empty()) n.str("tool", m->tool);
                });
            });
            // Planned arrests as they are reported upwards: no names, and nothing that the crews do not know themselves.
            std::vector<const Operation*> planned;
            for (auto o = y.operations.rbegin(); o != y.operations.rend() && planned.size() < 12; ++o) planned.push_back(&*o);
            list(s.key("operations"), planned, [&](const Operation* v) {
                Obj o(out);
                o.integer("id", v->id);
                o.integer("agency", v->agency);
                o.integer("file", v->file);
                o.integer("incident", v->incident);
                o.str("commander", v->commander == kNone ? "" : at(w.people, v->commander).name);
                o.integer("district", v->building == kNone ? kNone : at(w.buildings, v->building).district);
                o.str("stage", nameOf(kOpStageNames, v->stage));
                o.str("result", nameOf(kOpResultNames, v->result));
                o.num("evidence", v->evidence, 2);
                o.num("risk", v->risk, 2);
                o.integer("crews", sizeOf(v->units));
                o.integer("delays", v->delays);
                o.integer("asked", v->asked);
                o.integer("planned", v->planned);
                list(o.key("notes"), v->notes, [&](const OpNote& n) {
                    Obj m(out);
                    m.integer("at", n.t);
                    m.str("text", n.text);
                });
            });
            s.num("government_confidence", y.cabinet, 2);
            // Accounts and official findings. Whether a finding is right is something nobody can look up.
            std::vector<const Inquiry*> recent;
            for (auto q = y.inquiries.rbegin(); q != y.inquiries.rend() && recent.size() < 14; ++q) recent.push_back(&*q);
            list(s.key("inquiries"), recent, [&](const Inquiry* q) {
                Obj o(out);
                o.integer("opened", q->opened);
                o.str("about", nameOf(kAboutNames, q->about));
                o.str("officer", at(w.people, q->officer).name);
                o.integer("agency", q->agency);
                o.integer("district", q->district);
                o.flag("independent", q->independent);
                o.flag("reopened", q->reopened);
                o.flag("complaint", q->complaint);
                int against = 0, support = 0;
                bool film = false;
                for (const auto& a : q->accounts)
                    against += a.claim > 0.5, support += a.claim < 0.3, film |= a.source == Source::Recording;
                o.integer("accounts_against", against);
                o.integer("accounts_support", support);
                o.flag("recording", film);
                o.flag("open", !q->closed);
                if (q->closed)
                    o.str("finding", nameOf(kNatureNames, q->finding)), o.str("sanction", nameOf(kSanctionNames, q->sanction));
            });
            list(s.key("assessments"), y.assessments, [&](const Assessment& a) {
                Obj o(out);
                o.integer("agency", a.agency);
                o.integer("district", a.district);
                o.integer("at", a.t);
                o.num("confidence", a.confidence, 2);
                o.integer("members", a.members);
                o.flag("external", a.external && a.confidence > 0.5);
            });
        }
        list(j.key("incidents"), w.activeIncidents, [&](Id id) {
            const Incident& i = at(w.incidents, id);
            if (i.status == IncidentStatus::Undetected) return; // nobody has told the Director yet
            const Node& n = at(w.nodes, i.node);
            Obj o(out);
            o.integer("id", i.id);
            const auto report = std::find_if(w.regional.reports.begin(), w.regional.reports.end(),
                                             [&](const AgencyReport& r) { return r.incident == id && r.agency == i.lead; });
            const bool hasReport = report != w.regional.reports.end();
            const Id knownType = hasReport ? report->type : i.reportedType;
            o.str("type", at(w.scenario.incidentTypes, knownType).label);
            o.flag("lawful", at(w.scenario.incidentTypes, knownType).lawful);
            o.str("status", nameOf(kIncidentStatusNames, i.status));
            o.num("severity", hasReport ? report->severity : i.certainty >= 1 ? i.severity : i.reportedSeverity, 2);
            o.num("certainty", hasReport ? report->certainty : i.certainty, 2);
            if (hasReport) {
                o.integer("assessment_updated", report->updated);
                int sources = 0;
                for (const auto& r : w.regional.reports) sources += r.incident == id;
                o.integer("assessment_sources", sources);
            }
            o.integer("lead", i.lead);
            o.integer("district", i.district);
            o.integer("units", sizeOf(i.units));
            const ControlledScene* scene = nullptr;
            for (const auto& q : w.emergency.scenes)
                if (q.incident == id) scene = &q;
            if (scene) o.str("scene", kSceneStageNames[idx(scene->stage)]);
            o.flag("disputed", i.disputed);
            o.integer("minutes", (w.now - i.reported) / 60);
            const bool inBuilding = i.building != kNone;
            const Spot* spot = nullptr; // where exactly, if somebody has said so
            for (const auto& q : w.society.spots)
                if (q.incident == i.id) spot = &q;
            o.num("x", spot ? spot->place.x : inBuilding ? at(w.buildings, i.building).x : n.x, 1);
            o.num("y", spot ? spot->place.y : inBuilding ? at(w.buildings, i.building).y : n.y, 1);
        });
        emergencySection(sim, j, out);
        list(j.key("agents"), w.movers, [&](const Mover& m) { // compact: kind, x, y, owner, agency, mode
            if (!m.active) return;
            double x, y, h;
            sim.moverPosition(m, x, y, h);
            const Id agency = m.kind == MoverKind::Unit ? at(w.units, m.owner).agency : kNone;
            out += '[' + std::to_string(static_cast<int>(m.kind)) + ',' + std::to_string(std::lround(x)) + ',' +
                   std::to_string(std::lround(y)) + ',' + std::to_string(m.owner) + ',' + std::to_string(agency) + ',' +
                   std::to_string(static_cast<int>(m.mode)) + ']';
        });
        std::map<Id, const Damage*> hurt; // a crew at an incident finishes its work in a damaged vehicle
        for (const auto& d : w.damages)
            if (d.kind == TargetKind::Vehicle && d.stage != RecoveryStage::Reopened) hurt[d.target] = &d;
        list(j.key("units"), w.units, [&](const Unit& u) {
            if (u.status == UnitStatus::OffDuty) return;
            double x, y, h;
            sim.vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
            Obj o(out);
            o.integer("id", u.id);
            o.integer("agency", u.agency);
            o.str("callsign", at(w.vehicles, u.vehicle).callsign);
            o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, u.vehicle).kind));
            o.integer("vehicle_id", u.vehicle);
            o.str("status", nameOf(kUnitStatusNames, u.status));
            if (const Assignment* a = sim.assignmentOf(u.id)) {
                o.str("task", nameOf(kAssignmentKindNames, a->kind));
                if (a->incident != kNone) o.integer("incident", a->incident);
                if (a->origin == TaskOrigin::Player) o.flag("directed", true);
            }
            if (const auto hit = hurt.find(u.vehicle); hit != hurt.end())
                list(o.key("dents"), hit->second->hits, [&](const Hit& c) { dent(out, c); });
            o.num("x", x, 0);
            o.num("y", y, 0);
        });
        list(j.key("roads"), w.edges, [&](const Edge& e) { // load ratio, condition in percent, closed
            out += '[' + std::to_string(std::lround(100 * std::min(3.0, e.load / e.capacity))) + ',' +
                   std::to_string(std::lround(100 * e.condition)) + ',' + (e.closures ? "1" : "0") + ']';
        });
        // Same stable edge ordering as roads; forward and reverse lane counts.
        list(j.key("road_obstructions"), w.edges, [&](const Edge& e) {
            const Id id = static_cast<Id>(&e - w.edges.data());
            out += '[' + std::to_string(sim.stationaryObstructions(id, e.from)) + ',' +
                   std::to_string(sim.stationaryObstructions(id, e.to)) + ']';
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
            o.integer("target", d.target);
            o.integer("cell", d.cell);
            o.str("cause", nameOf(kDamageCauseNames, d.cause));
            o.str("stall", nameOf(kStallReasonNames, d.stall));
            o.integer("parts", sizeOf(d.hits));
            o.integer("setbacks", d.setbacks);
            o.str("cordon", d.cordon == kNone ? "" : at(w.edges, d.cordon).name);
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
            o.integer("days_left",
                      std::max<SimTime>(0, (r.kind == RequestKind::Emergency ? 0 : 14) - (w.now - r.created) / kDay));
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
        if (w.law.enabled) { // breaches that nobody has found are not mentioned
            const LawState& l = w.law;
            Obj s(j.key("law"));
            s.flag("emergency", sim.emergency());
            if (sim.emergency()) s.integer("emergency_until", l.emergencies.back().until);
            list(s.key("emergencies"), l.emergencies, [&](const Emergency& e) {
                Obj o(out);
                o.integer("since", e.since);
                o.integer("until", e.until);
                o.str("by", e.by);
                o.integer("calls", e.calls);
                o.integer("crews", e.crews);
                o.str("review", !e.reviewed ? "" : e.justified ? "justified" : "not justified");
            });
            std::vector<const Plea*> recent;
            for (auto p = l.pleas.rbegin(); p != l.pleas.rend() && recent.size() < 20; ++p) recent.push_back(&*p);
            list(s.key("requests"), recent, [&](const Plea* p) {
                Obj o(out);
                o.str("kind", nameOf(kPleaKindNames, p->kind));
                o.str("state", nameOf(kPleaStateNames, p->state));
                o.integer("from", p->from);
                o.integer("to", p->to);
                o.integer("at", p->asked);
                o.str("section", p->section);
                o.str("reason", p->reason);
                o.integer("crews", p->crews);
                o.flag("standing", p->incident == kNone);
            });
            std::vector<const Breach*> found;
            for (auto b = l.breaches.rbegin(); b != l.breaches.rend() && found.size() < 12; ++b)
                if (b->found) found.push_back(&*b);
            list(s.key("breaches"), found, [&](const Breach* b) {
                Obj o(out);
                o.integer("agency", b->agency);
                o.integer("at", b->t);
                o.integer("found", b->found);
                o.str("section", b->section);
                o.str("text", b->text);
            });
            list(s.key("workload"), l.strain, [&](double x) { appendNumber(out, std::round(100 * x) / 100); });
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
        est::stateSection(sim, j, out);
    }
    return out;
}

std::string detailJson(const Simulation& sim, const std::string& kind, Id id) {
    const World& w = sim.w;
    std::string out;
    {
        Obj j(out);
        const auto valid = [&](const auto& v) { return id >= 0 && id < sizeOf(v); };
        if (kind == "incident_brief" && w.regional.enabled && valid(w.incidents) &&
            at(w.incidents, id).status != IncidentStatus::Undetected) {
            j.integer("incident", id);
            list(j.key("reports"), w.regional.reports, [&](const AgencyReport& report) {
                if (report.incident != id) return;
                Obj r(out);
                r.integer("agency", report.agency);
                r.str("type", at(w.scenario.incidentTypes, report.type).label);
                r.integer("received", report.received);
                r.integer("updated", report.updated);
                r.num("severity", report.severity, 2);
                r.num("certainty", report.certainty, 2);
                r.flag("observed", report.observed);
                r.str("initial_type", at(w.scenario.incidentTypes, report.initialType).label);
                r.num("initial_certainty", report.initialCertainty, 2);
            });
        } else if (kind == "road_clearance" && valid(w.edges)) {
            const auto& e = at(w.edges, id);
            j.str("backend", physics::vehicleSweepBackend());
            j.integer("now", w.now);
            j.integer("edge", id);
            const std::array<Id, 2> directions{e.from, e.to};
            list(j.key("directions"), directions, [&](Id from) {
                Obj lane(out);
                const auto scan = sim.roadClearance(id, from);
                lane.integer("from", from);
                lane.flag("valid", scan.valid);
                lane.num("length", scan.length, 2);
                lane.integer("indexed", sim.stationaryObstructions(id, from));
                list(lane.key("contacts"), scan.contacts, [&](const Simulation::ClearanceContact& hit) {
                    Obj c(out);
                    c.integer("vehicle", hit.vehicle);
                    c.num("distance", hit.distance, 2);
                    // Illustrative assumptions. This forecast does not change motion.
                    constexpr double deceleration = 3.0, reaction = 1.0, gap = 1.0;
                    if (const auto f = physics::forecastBraking(e.speed, hit.distance, deceleration, reaction, gap)) {
                        Obj b(c.key("braking_forecast"));
                        b.num("speed_mps", e.speed, 2);
                        b.num("deceleration_mps2", deceleration, 2);
                        b.num("reaction_seconds", reaction, 2);
                        b.num("safety_gap_m", gap, 2);
                        b.num("stopping_distance_m", f->stoppingDistance, 2);
                        b.num("stopping_seconds", f->stoppingSeconds, 2);
                        b.num("available_distance_m", f->availableDistance, 2);
                        b.flag("can_stop", f->canStop);
                    }
                });
            });
        } else if (kind == "official" && valid(w.officials)) {
            const Official& o = at(w.officials, id);
            officialSummary(sim, o, j.key("official"));
            est::dossier(sim, id, j, out);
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
                officialSummary(sim, o, q.key("official"));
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
            j.num("recruitment_drives", ag.spentRecruitment, 0);
            j.num("community_outreach", ag.spentOutreach, 0);
            j.num("joint_operations", ag.spentJointOperations, 0);
            j.num("legacy_training_ledger", ag.legacyTrainingLedger, 0);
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
        } else if (kind == "roster" && sim.minds() && valid(w.agencies)) {
            list(j.key("officers"), w.people, [&](const Person& p) {
                if (p.agency == id && p.status < PersonStatus::Retired) officerSummary(sim, p, out);
            });
        } else if (kind == "officer" && sim.minds() && valid(w.people)) {
            officerDetail(sim, at(w.people, id), j, out);
            est::serviceRecord(sim, id, j, out); // division, equipment and duty of care
        } else if (kind == "building" && valid(w.buildings)) {
            const Building& b = at(w.buildings, id);
            j.str("name", b.name);
            j.str("kind", nameOf(kBuildingKindNames, b.kind));
            j.num("condition", b.condition, 2);
            j.integer("occupants", b.occupants);
            j.strings("history", b.history, 12);
        } else if (kind == "vehicle" && valid(w.vehicles)) {
            const Vehicle& v = at(w.vehicles, id);
            j.str("kind", nameOf(kVehicleKindNames, v.kind));
            j.str("callsign", v.callsign);
            j.str("status", nameOf(kVehicleStatusNames, v.status));
            j.str("place", v.mover != kNone ? "moving" : nameOf(kPlaceKindNames, v.place.kind));
            j.str("home", at(w.buildings, v.home).name);
            j.integer("agency", v.agency);
            j.integer("owner", v.owner);
            j.integer("owner_officer", v.ownerOfficer);
            j.integer("driver", v.driver);
            j.integer("unit", v.unit);
            j.num("condition", v.condition, 2);
            j.num("km", v.metres / 1000, 0);
            j.num("fuel", sim.fuelOf(v.id), 2);
            j.integer("trips", v.trips);
            double x, y, h;
            sim.vehiclePosition(v, x, y, h);
            j.num("x", x, 1);
            j.num("y", y, 1);
            j.strings("history", v.history, 12);
        } else if (kind == "civilian" && valid(w.civilians)) {
            const Civilian& c = at(w.civilians, id);
            j.str("state", nameOf(kCivilianStateNames, c.state));
            j.str("mode", nameOf(kTravelModeNames, c.mode));
            j.str("home", at(w.buildings, c.home).name);
            j.str("work", c.work == kNone ? "" : at(w.buildings, c.work).name);
            j.str("destination", c.destination == kNone ? "" : at(w.buildings, c.destination).name);
            j.str("reaction", c.reactionUntil > w.now ? nameOf(kReactionNames, c.reaction) : "none");
            const Identity who = identityOf(c.body.look);
            j.str("name", who.name);
            j.integer("age", who.age + w.now / kDay / kDaysPerYear);
            j.str("leg", nameOf(kLegNames, c.body.leg));
            j.integer("car", c.body.car);
            j.num("health", c.body.health, 2);
            double x, y, h;
            sim.bodyPosition(c.body, x, y, h);
            j.num("x", x, 1);
            j.num("y", y, 1);
        } else if (!est::detail(sim, kind, id, j, out)) {
            j.str("error", "unknown item");
        }
    }
    return out;
}

} // namespace metro
