// SPDX-License-Identifier: Apache-2.0
#include "Establishment/View.h"
#include "Establishment/Establishment.h"
#include "World/View.h"

#include <cmath>
#include <algorithm>
#include <numeric>

namespace metro::est {

namespace {
void writeScores(std::string& out, const Scores& s) {
    list(out, s, [&](double v) { appendNumber(out, std::round(v * 100) / 100); });
}
template <class V> size_t lastFrom(const V& v, size_t n) { return v.size() > n ? v.size() - n : 0; }

/// The state a client should draw: long arms are slung and side equipment holstered unless the crew is at a dangerous scene.
const char* carriedState(const Simulation& sim, const Unit& u, Category c, bool selective) {
    const Carry k = carry(c);
    if (!k.inHand) return "worn";
    const World& w = sim.w;
    if (u.status == UnitStatus::OnScene && u.incident != kNone) {
        const Incident& i = at(w.incidents, u.incident);
        const IncidentTypeDef& t = at(w.scenario.incidentTypes, i.type);
        if (!t.lawful && t.hazard.distrust > 0) {
            if (c == Category::Shield) return "carried";
            if (c == Category::LessLethalLauncher && i.severity > 0.4 && i.severity <= 0.6) return "carried";
            if (i.severity > 0.6 && (c == Category::Carbine || (c == Category::ConductedDevice && !selective))) return "carried";
        }
        if ((c == Category::MedicalKit || c == Category::TraumaKit) && t.key == "medical_emergency") return "carried";
    }
    const SimTime hour = w.now % kDay / kHour;
    if (c == Category::Flashlight && (hour >= 21 || hour < 5) && u.status == UnitStatus::OnScene) return "carried";
    return "holstered";
}

void writeItem(const World& w, Id id, std::string& out) {
    const Item& i = at(w.establishment.items, id);
    const ItemModel& m = at(w.establishment.models, i.model);
    // A loss nobody has noticed yet still looks like an item in service.
    const bool unnoticed = i.status == ItemStatus::Missing && i.inspected < 0;
    Obj o(out);
    o.integer("id", id);
    o.str("model", m.name);
    o.str("maker", m.maker);
    o.str("category", nameOf(kCategoryNames, m.category));
    o.str("status", unnoticed ? "in_service" : nameOf(kItemStatusNames, i.status));
    o.num("condition", i.condition, 2);
    o.num("cost", m.cost, 0);
    o.num("weight", m.weight, 1);
    o.str("holder", i.person == kNo ? "" : at(w.people, i.person).name);
    o.str("division", i.division == kNo ? "" : at(w.establishment.divisions, i.division).name);
    o.str("location", i.building == kNo ? "" : at(w.buildings, i.building).name);
    o.str("asset", m.asset);
    o.integer("replaces", i.replaces);
    o.strings("history", i.history);
}

void writeOfficer(const Simulation& sim, Id id, Obj& j, std::string& out) {
    const World& w = sim.w;
    const Person& p = at(w.people, id);
    j.integer("id", id);
    j.str("name", p.name);
    static constexpr const char* ranks[] = {"constable", "sergeant", "inspector", "superintendent"};
    j.str("rank", ranks[std::clamp(p.rank, 0, 3)]);
    j.integer("agency", p.agency);
    j.str("status", nameOf(kPersonStatusNames, p.status));
    j.num("age", p.ageYears, 0);
    j.num("experience", p.experience, 1);
    j.str("morale", band(p.morale));
    j.str("fatigue", p.fatigue > 0.7 ? "exhausted" : p.fatigue > 0.4 ? "tired" : "rested");
    j.integer("commendations", p.commendations);
    j.integer("complaints", p.complaints);
    j.integer("unit", p.unit);
    serviceRecord(sim, id, j, out);
}
} // namespace

void serviceRecord(const Simulation& sim, Id id, Obj& j, std::string& out) {
    const World& w = sim.w;
    const State& e = w.establishment;
    const Person& p = at(w.people, id);
    if (id >= sizeOf(e.members)) return;
    const Member& m = at(e.members, id);
    j.integer("division", m.division);
    j.str("division_name", m.division == kNo ? "" : at(e.divisions, m.division).name);
    j.str("qualification", band(m.qualification));
    j.num("health", m.health, 2); // recovery from injuries; an officer's general health is part of the character
    j.integer("injuries", m.injuries);
    j.integer("confrontations", m.contacts);
    double load = 0;
    for (Id i : m.items) load += at(e.models, at(e.items, i).model).weight;
    j.num("load", load, 1);
    const bool selective = m.division != kNo && facts(at(e.divisions, m.division).kind).selective;
    list(j.key("equipment"), m.items, [&](Id i) {
        const ItemModel& k = at(e.models, at(e.items, i).model);
        const Carry c = carry(k.category);
        const char* state =
            p.unit == kNone ? (c.inHand ? "holstered" : "worn") : carriedState(sim, at(w.units, p.unit), k.category, selective);
        Obj o(out);
        o.integer("id", i);
        o.str("name", k.name);
        o.str("category", nameOf(kCategoryNames, k.category));
        o.str("asset", k.asset);
        o.str("state", state);
        o.str("socket", std::string_view(state) == "carried" ? c.inHand : c.socket);
        o.num("condition", at(e.items, i).condition, 2);
    });
    j.str("uniform", uniformOf(sim, id));
}

void writeDrawn(const Simulation& sim, int64_t who, Obj& o) {
    const Firearm* f = sim.firearmOf(who);
    if (!f || !f->drawn) return;
    o.integer("drawn", 1);
    const State& e = sim.w.establishment;
    if (f->item != kNone) o.str("weapon", nameOf(kCategoryNames, at(e.models, at(e.items, f->item).model).category));
}

const char* uniformOf(const Simulation& sim, Id person) {
    static constexpr const char* outfits[] = {
        "patrol", "traffic", "plain", "response", "public_order", "patrol", "canine", "flight", "marine",   "hazard",   "rescue",
        "plain",  "plain",   "plain", "forensic", "plain",        "plain",  "patrol", "medic",  "response", "technical"};
    static_assert(sizeof outfits / sizeof *outfits == kDivisionKinds);
    const State& e = sim.w.establishment;
    const Id division = at(e.members, person).division, unit = at(sim.w.people, person).unit;
    if (division == kNo) return "patrol";
    const DivisionKind kind = at(e.divisions, division).kind;
    // Specialists dress for it when they go out as such a team. In a patrol car they are patrol officers like the others.
    const bool specialist = kind == DivisionKind::Negotiation || kind == DivisionKind::TacticalMedical ||
                            kind == DivisionKind::ArmouredRescue || kind == DivisionKind::TechnicalSupport;
    if (specialist && unit != kNone && sim.specialistOf(at(sim.w.units, unit)) < 0) return "patrol";
    if ((kind == DivisionKind::SearchRescue || kind == DivisionKind::HazardDisposal) && unit != kNone)
        if (const Id v = at(sim.w.units, unit).vehicle; v != kNone && (at(sim.w.vehicles, v).kind == VehicleKind::PatrolCar ||
                                                                       at(sim.w.vehicles, v).kind == VehicleKind::Suv))
            return "patrol";
    return outfits[static_cast<size_t>(kind)];
}

namespace {

void writeDivision(const World& w, const Division& d, Obj& o) {
    o.integer("id", d.id);
    o.str("name", d.name);
    o.str("kind", nameOf(kDivisionNames, d.kind));
    o.str("status", nameOf(kDivisionStatusNames, d.status));
    o.integer("commander", d.commander);
    o.str("commander_name", d.commander == kNo ? "" : at(w.officials, d.commander).name);
    o.integer("commander_person", d.commander == kNo ? kNo : at(w.officials, d.commander).person);
    o.str("supervisor", d.supervisor == kNo ? "" : at(w.people, d.supervisor).name);
    o.integer("members", sizeOf(d.members));
    o.integer("posts", d.establishment);
    o.integer("vehicles", sizeOf(d.vehicles));
    o.num("readiness", d.readiness, 2);
    o.num("training", d.training, 2);
    o.num("equipment", d.equipment, 2);
    o.integer("calls", d.calls);
    o.integer("successes", d.successes);
    o.integer("failures", d.failures);
    o.str("focus", d.focus);
    o.integer("founded", d.founded / kDay);
}

void writeDecisions(const World& w, std::string& out, size_t most, Id agency, Id official) {
    std::vector<const Decision*> v;
    const auto& all = w.establishment.decisions;
    for (size_t k = all.size(); k-- > 0 && v.size() < most;)
        if ((agency == kNo || all[k].agency == agency) && (official == kNo || all[k].official == official)) v.push_back(&all[k]);
    list(out, v, [&](const Decision* d) {
        Obj o(out);
        o.str("clock", clockText(d->t));
        o.integer("agency", d->agency);
        o.integer("official", d->official);
        o.str("official_name", at(w.officials, d->official).name);
        o.str("plan", nameOf(kPlanNames, d->plan));
        o.str("text", d->text);
        o.str("why", d->why);
        o.str("result", !d->reviewed                    ? "too early to tell"
                        : d->after - d->before > 0.015  ? "things improved"
                        : d->after - d->before < -0.015 ? "things got worse"
                                                        : "little changed");
    });
}

void writeTenures(const World& w, Id agency, Id official, std::string& out) {
    std::vector<std::pair<Id, const Tenure*>> v;
    for (Id a = 0; a < sizeOf(w.establishment.agencies); ++a)
        for (const auto& t : at(w.establishment.agencies, a).chiefs)
            if ((agency == kNo || a == agency) && (official == kNo || t.official == official)) v.push_back({a, &t});
    list(out, v, [&](const auto& x) {
        const Tenure& t = *x.second;
        Obj o(out);
        o.integer("agency", x.first);
        o.integer("official", t.official);
        o.str("name", at(w.officials, t.official).name);
        o.integer("from", t.from / kDay);
        o.integer("to", t.to < 0 ? -1 : t.to / kDay);
        o.flag("acting", t.acting);
        o.str("why", t.why);
        writeScores(o.key("start"), t.start);
        writeScores(o.key("end"), t.to < 0 ? at(w.establishment.agencies, x.first).scores : t.end);
    });
}

void writeCase(const World& w, const Case& c, std::string& out) {
    Obj o(out);
    o.integer("id", c.id);
    o.integer("agency", c.agency);
    o.str("kind", c.kind);
    o.str("text", c.text + (c.similar ? " " + std::to_string(c.similar) + " similar complaints." : ""));
    o.str("stage", nameOf(kCaseStageNames, c.stage));
    o.str("reviewer", c.reviewer == kNo ? "Independent commission" : at(w.establishment.divisions, c.reviewer).name);
    o.str("outcome", c.outcome);
    o.flag("upheld", c.upheld);
    o.integer("opened", c.opened / kDay);
    o.integer("closed", c.stage == CaseStage::Closed ? c.closed / kDay : -1);
}
} // namespace

void officialFields(const Simulation& sim, Id id, Obj& j) {
    const World& w = sim.w;
    const State& e = w.establishment;
    if (id >= sizeOf(e.profiles)) return;
    std::string post;
    for (const auto& ag : w.agencies)
        for (const auto& p : ag.positions)
            if (p.holder == id) post = p.title + ", " + ag.shortName;
    for (const auto& d : e.divisions)
        if (d.commander == id && d.status != DivisionStatus::Dissolved)
            post = "Commander, " + d.name + ", " + at(w.agencies, d.agency).shortName;
    j.str("post", post);
    j.str("origin", at(e.profiles, id).origin);
    j.num("salary", at(e.profiles, id).salary, 0);
    // The approach becomes visible once somebody has been seen to decide things.
    int seen = 0;
    for (const auto& d : e.decisions) seen += d.official == id;
    j.str("approach", seen >= 3 ? facts(at(e.profiles, id).philosophy).title : "");
}

void dossier(const Simulation& sim, Id id, Obj& j, std::string& out) {
    const World& w = sim.w;
    if (id >= sizeOf(w.establishment.profiles)) return;
    const Profile& p = at(w.establishment.profiles, id);
    j.strings("education", p.education);
    j.strings("employment", p.employment);
    std::vector<std::string> known;
    for (const auto& d : p.discipline)
        if (d.disclosed) known.push_back(d.text);
    j.strings("discipline", known);
    j.str("proposal", p.proposal);
    j.str("aspiration", p.aspiration);
    j.str("mentor", p.mentor == kNo ? "" : at(w.officials, p.mentor).name);
    list(j.key("relations"), at(w.officials, id).relations, [&](const Relation& r) {
        if (std::abs(r.trust) < 0.2) return;
        Obj o(out);
        o.str("name", at(w.officials, r.other).name);
        o.str("kind", r.trust > 0.5 ? "ally" : r.trust > 0 ? "good terms" : r.trust > -0.45 ? "tension" : "rival");
    });
    writeDecisions(w, j.key("decisions"), 24, kNo, id);
    writeTenures(w, kNo, id, j.key("tenures"));
}

void stateSection(const Simulation& sim, Obj& root, std::string& out) {
    const World& w = sim.w;
    const State& e = w.establishment;
    Obj j(root.key("establishment"));
    const Command* board = activeBoard(w);
    j.integer("minister_board", board ? board->a : kNo);
    j.integer("minister_busy_until", board ? board->t + kBoardDuration : 0);
    list(j.key("agencies"), e.agencies, [&](const Institution& i) {
        const Id id = static_cast<Id>(&i - e.agencies.data());
        Obj o(out);
        writeScores(o.key("scores"), i.scores);
        o.num("shortage", i.shortage, 2);
        o.str("successor", i.successor == kNo ? "" : at(w.officials, i.successor).name);
        o.str("goal", i.goal < 0 ? "" : kPlanNames[i.goal]);
        std::vector<const Division*> own;
        for (const auto& d : e.divisions)
            if (d.agency == id && d.status != DivisionStatus::Dissolved) own.push_back(&d);
        list(o.key("divisions"), own, [&](const Division* d) {
            Obj q(out);
            q.integer("id", d->id);
            q.str("name", d->name);
            q.str("status", nameOf(kDivisionStatusNames, d->status));
            q.integer("members", sizeOf(d->members));
            q.num("readiness", d->readiness, 2);
        });
    });
    list(j.key("searches"), e.searches, [&](const Search& q) {
        if (!q.open) return;
        Obj o(out);
        o.integer("id", q.id);
        o.integer("agency", q.agency);
        o.integer("candidates",
                  std::count_if(q.candidates.begin(), q.candidates.end(), [](const Candidacy& c) { return !c.withdrawn; }));
        o.integer("days_left", std::max<SimTime>(0, 60 - (w.now - q.opened) / kDay));
    });
    list(j.key("concerns"), e.concerns, [&](const Concern& c) {
        if (!c.open && w.now - c.t > 120 * kDay) return;
        Obj o(out);
        o.integer("id", c.id);
        o.integer("agency", c.agency);
        o.str("kind", nameOf(kConcernKindNames, c.kind));
        o.str("text", c.text);
        o.integer("policy", c.policy);
        o.num("suggested", c.suggested, 2);
        o.flag("open", c.open);
        o.str("outcome", c.outcome);
        o.str("clock", clockText(c.t));
    });
    writeDecisions(w, j.key("decisions"), 16, kNo, kNo);
    const std::vector<Encounter> recent(e.encounters.begin() + static_cast<std::ptrdiff_t>(lastFrom(e.encounters, 12)),
                                        e.encounters.end());
    list(j.key("encounters"), recent, [&](const Encounter& v) {
        Obj o(out);
        o.integer("seq", v.seq);
        o.integer("t", v.t);
        o.integer("unit", v.unit);
        o.integer("person", v.person);
        o.integer("incident", v.incident);
        o.str("tool", v.tool);
        o.num("harm", v.harm, 2);
        o.num("absorbed", v.absorbed, 2);
        o.flag("treated", v.treated);
        o.num("x", v.x, 1);
        o.num("y", v.y, 1);
        o.str("text", v.text);
    });
    j.integer("open_cases",
              std::count_if(e.cases.begin(), e.cases.end(), [](const Case& c) { return c.stage != CaseStage::Closed; }));
}

bool detail(const Simulation& sim, const std::string& kind, Id id, Obj& j, std::string& out) {
    const World& w = sim.w;
    const State& e = w.establishment;
    const auto valid = [&](const auto& v) { return id >= 0 && id < sizeOf(v); };
    if (kind == "organisation" && valid(e.agencies)) {
        const Agency& ag = at(w.agencies, id);
        const Institution& i = at(e.agencies, id);
        j.str("name", ag.name);
        j.num("training_standard", i.trainingStandard, 2);
        j.str("recruitment_focus", i.recruitFocus < 0 ? "" : kDivisionNames[i.recruitFocus]);
        int leading = 0;
        for (int k = 1; k < kPhilosophies; ++k)
            if (at(i.ethos, k) > at(i.ethos, leading)) leading = k;
        j.str("culture", facts(static_cast<Philosophy>(leading)).title); // how the service is used to working, whoever leads it
        list(j.key("positions"), ag.positions, [&](const Position& p) {
            Obj o(out);
            o.str("title", p.title);
            o.integer("official", p.holder);
            o.str("name", p.holder == kNone ? "" : at(w.officials, p.holder).name);
            o.flag("acting", p.acting);
            o.integer("since", p.since / kDay);
        });
        list(j.key("divisions"), e.divisions, [&](const Division& d) {
            if (d.agency != id) return;
            Obj o(out);
            writeDivision(w, d, o);
            if (d.status == DivisionStatus::Dissolved) o.integer("dissolved", d.dissolved / kDay);
        });
        writeDecisions(w, j.key("decisions"), 40, id, kNo);
        writeTenures(w, id, kNo, j.key("tenures"));
        return true;
    }
    if (kind == "results" && valid(e.agencies)) {
        const Institution& i = at(e.agencies, id);
        list(j.key("measures"), kMeasureNames, [&](const char* s) { appendQuoted(out, s); });
        writeScores(j.key("scores"), i.scores);
        list(j.key("months"), i.months, [&](const Scores& s) { writeScores(out, s); });
        list(j.key("reviews"), i.reviews, [&](const Review& r) {
            Obj o(out);
            o.str("clock", clockText(r.t));
            o.str("chief", r.chief == kNo ? "" : at(w.officials, r.chief).name);
            o.str("finding", r.finding);
            writeScores(o.key("scores"), r.scores);
        });
        // What each directive became in practice, and what the public saw meanwhile.
        const Agency& ag = at(w.agencies, id);
        list(j.key("policies"), kPolicyNames, [&](const char* const& name) {
            const Id k = static_cast<Id>(&name - kPolicyNames);
            Obj o(out);
            o.str("policy", name);
            o.num("directive", at(ag.directive, k), 2);
            o.num("practice", at(ag.effective, k), 2);
        });
        return true;
    }
    if (kind == "search" && valid(e.searches)) {
        const Search& q = at(e.searches, id);
        j.integer("id", id);
        j.integer("agency", q.agency);
        j.flag("open", q.open);
        j.integer("days_left", std::max<SimTime>(0, 60 - (w.now - q.opened) / kDay));
        list(j.key("topics"), kAttributeNames, [&](const char* s) { appendQuoted(out, s); });
        list(j.key("candidates"), q.candidates, [&](const Candidacy& c) {
            const Official& o = at(w.officials, c.official);
            const Profile& p = at(e.profiles, c.official);
            Obj x(out);
            x.integer("official", c.official);
            x.str("name", o.name);
            x.str("source", c.source);
            x.num("experience", o.experience, 0);
            x.num("salary", p.salary, 0);
            x.str("proposal", p.proposal);
            x.str("aspiration", p.aspiration);
            x.strings("education", p.education);
            x.strings("employment", p.employment);
            x.strings("career", o.career);
            x.flag("withdrawn", c.withdrawn);
            list(x.key("evidence"), c.evidence, [&](const Evidence& v) {
                Obj y(out);
                y.str("kind", nameOf(kEvidenceKindNames, v.kind));
                y.str("topic", nameOf(kAttributeNames, v.topic));
                y.str("source", v.source);
                y.str("text", v.text);
                y.str("weight", v.spread < 0.1 ? "tested" : v.spread < 0.19 ? "second-hand" : "impression");
            });
        });
        return true;
    }
    if (kind == "division" && valid(e.divisions)) {
        const Division& d = at(e.divisions, id);
        writeDivision(w, d, j);
        j.integer("agency", d.agency);
        list(j.key("staff"), d.members, [&](Id p) {
            const Person& q = at(w.people, p);
            Obj o(out);
            o.integer("id", p);
            o.str("name", q.name);
            o.integer("rank", q.rank);
            o.str("status", nameOf(kPersonStatusNames, q.status));
            o.str("qualification", band(at(e.members, p).qualification));
            o.num("health", at(e.members, p).health, 2);
            o.num("kit", at(e.members, p).kit, 2);
            o.integer("unit", q.unit);
        });
        list(j.key("fleet"), d.vehicles, [&](Id v) { appendQuoted(out, at(w.vehicles, v).callsign); });
        list(j.key("requirements"),
             loadout(d.kind, at(e.agencies, d.agency).armed, w.scenario.society && !w.scenario.legislation.empty()),
             [&](const Need& n) {
                 int have = 0;
                 for (Id p : d.members)
                     for (Id i : at(e.members, p).items) have += at(e.models, at(e.items, i).model).category == n.category;
                 Obj o(out);
                 o.str("category", nameOf(kCategoryNames, n.category));
                 o.integer("required", n.perMember >= 1
                                           ? sizeOf(d.members)
                                           : std::max(1, static_cast<int>(std::ceil(n.perMember * sizeOf(d.members)))));
                 o.integer("issued", have);
             });
        j.strings("history", d.history);
        return true;
    }
    if (kind == "member" && valid(w.people)) { // service record, equipment and place, for every city
        writeOfficer(sim, id, j, out);
        double x, y, h;
        const Person& p = at(w.people, id);
        sim.bodyPosition(p.body, x, y, h);
        j.str("place", nameOf(kPlaceKindNames, p.body.at.kind));
        j.str("leg", nameOf(kLegNames, p.body.leg));
        j.integer("car", p.body.car);
        j.flag("equipped", p.equipped);
        j.num("x", x, 1);
        j.num("y", y, 1);
        return true;
    }
    if (kind == "crew" && valid(w.units)) {
        const Unit& u = at(w.units, id);
        j.integer("unit", id);
        j.integer("agency", u.agency);
        j.num("readiness", crewReadiness(sim, id), 2);
        list(j.key("officers"), u.crew, [&](Id p) {
            Obj o(out);
            writeOfficer(sim, p, o, out);
        });
        return true;
    }
    if (kind == "inventory" && valid(e.agencies)) {
        std::array<std::array<int, 5>, kCategories> count{};
        std::array<double, kCategories> condition{}, value{};
        for (const auto& i : e.items) {
            if (i.agency != id) continue;
            const ItemModel& m = at(e.models, i.model);
            const Id c = static_cast<Id>(m.category);
            const ItemStatus shown = i.status == ItemStatus::Missing && i.inspected < 0 ? ItemStatus::InService : i.status;
            ++at(count, c)[idx(shown)];
            if (shown <= ItemStatus::Workshop) at(condition, c) += i.condition, at(value, c) += m.cost * i.condition;
        }
        list(j.key("categories"), kCategoryNames, [&](const char* const& name) {
            const Id c = static_cast<Id>(&name - kCategoryNames);
            const auto& n = at(count, c);
            const int held = n[0] + n[1] + n[2];
            if (!held && !n[3] && !n[4]) return;
            Obj o(out);
            o.str("category", name);
            for (size_t k = 0; k < n.size(); ++k) o.integer(kItemStatusNames[k], n[k]);
            o.num("condition", held ? at(condition, c) / held : 0, 2);
            o.num("value", at(value, c), 0);
        });
        std::vector<Id> latest; // the newest and the missing; a full list would be too long to read
        for (Id i = sizeOf(e.items); i-- > 0 && latest.size() < 60;)
            if (at(e.items, i).agency == id && at(e.items, i).status != ItemStatus::Retired) latest.push_back(i);
        list(j.key("items"), latest, [&](Id i) { writeItem(w, i, out); });
        return true;
    }
    if (kind == "item" && valid(e.items)) {
        writeItem(w, id, j.key("item"));
        return true;
    }
    if (kind == "procurement" && valid(e.agencies)) {
        std::vector<const Order*> v;
        for (size_t k = e.orders.size(); k-- > 0 && v.size() < 60;)
            if (e.orders[k].agency == id) v.push_back(&e.orders[k]);
        list(j.key("orders"), v, [&](const Order* o) {
            Obj q(out);
            q.integer("id", o->id);
            q.str("model", at(e.models, o->model).name);
            q.str("category", nameOf(kCategoryNames, at(e.models, o->model).category));
            q.integer("quantity", o->quantity);
            q.str("supplier", at(e.suppliers, o->supplier).name);
            q.num("cost", o->unitPrice * o->quantity, 0);
            q.str("status", nameOf(kOrderStatusNames, o->status));
            q.str("proposed_by", o->proposer == kNo ? "" : at(w.officials, o->proposer).name);
            q.str("approved_by",
                  o->approver == kNo || o->status == OrderStatus::Refused ? "" : at(w.officials, o->approver).name);
            q.integer("day", o->proposed / kDay);
            q.integer("due", o->status == OrderStatus::Refused ? -1 : o->due / kDay);
            q.integer("delays", o->delays);
            q.str("reason", o->reason);
            q.str("note", o->note);
        });
        list(j.key("suppliers"), e.suppliers, [&](const Supplier& u) {
            Obj q(out);
            q.str("name", u.name);
            q.num("price", u.price, 2);
            q.integer("delivered", u.delivered);
            q.integer("late", u.late);
            q.integer("failed", u.failed);
            q.flag("trading", u.solvent);
        });
        return true;
    }
    if (kind == "finance" && valid(e.agencies)) {
        const Agency& ag = at(w.agencies, id);
        const Institution& i = at(e.agencies, id);
        j.num("income", w.securityEnvelope * ag.budgetShare / 12 * w.economyIndex, 0);
        j.num("balance", ag.balance, 0);
        // Internal account allocations are still agency money, but are not
        // available for general spending. Report both without changing budget rules.
        const double earmarked = std::accumulate(i.funds.begin(), i.funds.end(), 0.0);
        j.num("earmarked_funds", earmarked, 0);
        j.num("total_cash", ag.balance + earmarked, 0);
        list(j.key("accounts"), kAccountNames, [&](const char* const& name) {
            const Id k = static_cast<Id>(&name - kAccountNames);
            Obj o(out);
            o.str("name", name);
            o.num("share", at(i.split, k), 2);
            o.num("available", at(i.funds, k), 0);
            o.num("spent", at(i.spent, k), 0);
        });
        Obj o(j.key("spent"));
        o.num("payroll", ag.spentPayroll, 0);
        o.num("fleet", ag.spentFleet, 0);
        o.num("recruit_training", ag.spentTraining, 0);
        o.num("recruitment_drives", ag.spentRecruitment, 0);
        o.num("community_outreach", ag.spentOutreach, 0);
        o.num("joint_operations", ag.spentJointOperations, 0);
        o.num("legacy_training_ledger", ag.legacyTrainingLedger, 0);
        o.num("reforms", ag.spentReform, 0);
        o.num("division_running_costs", i.overheads, 0);
        o.num("leadership_changes", i.turnover, 0);
        o.num("losses", i.losses, 0);
        return true;
    }
    if (kind == "complaints" && valid(e.agencies)) {
        std::vector<const Case*> v;
        for (size_t k = e.cases.size(); k-- > 0 && v.size() < 60;)
            if (e.cases[k].agency == id) v.push_back(&e.cases[k]);
        list(j.key("cases"), v, [&](const Case* c) { writeCase(w, *c, out); });
        return true;
    }
    return false;
}

std::string catalogueJson(const std::vector<ItemModel>& models) {
    std::string out;
    list(out, models, [&](const ItemModel& m) {
        const Carry c = carry(m.category);
        Obj o(out);
        o.str("key", m.key);
        o.str("name", m.name);
        o.str("maker", m.maker);
        o.str("category", nameOf(kCategoryNames, m.category));
        o.num("cost", m.cost, 0);
        o.num("upkeep", m.upkeep, 0);
        o.num("weight", m.weight, 1);
        o.num("durability", m.durability, 1);
        o.num("training", m.training, 2);
        o.integer("authorisation", m.authorisation);
        o.num("quality", m.quality, 2);
        o.str("asset", m.asset);
        o.str("socket", c.socket);
        o.str("in_hand", c.inHand ? c.inHand : "");
    });
    return out;
}

} // namespace metro::est
