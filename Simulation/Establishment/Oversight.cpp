// SPDX-License-Identifier: Apache-2.0
// Contacts with hostile subjects, injuries, complaints, disciplinary proceedings and independent annual reviews.
#include "Establishment/Establishment.h"
#include "Physics/Encounter.h"

#include <algorithm>
#include <cmath>

namespace metro::est {

namespace {
constexpr size_t kEncounters = 60;
constexpr SimTime kWeek = 7 * kDay;
} // namespace

/// Called every five minutes for an incident with crews on scene. Lawful assemblies never lead here: they are not hostile.
void Establishment::contact(Incident& inc, double peril) {
    const IncidentTypeDef& t = at(w.scenario.incidentTypes, inc.type);
    if (e.schema == 0 || t.lawful || t.administrative || t.hazard.distrust <= 0 || inc.severity <= 0.35) return;
    Rng& r = e.contact;
    if (!r.chance(0.022 * inc.severity * peril)) return;
    std::vector<Id> present;
    for (Id u : inc.units)
        if (at(w.units, u).status == UnitStatus::OnScene && at(e.agencies, at(w.units, u).agency).armed &&
            !at(w.units, u).crew.empty())
            present.push_back(u);
    if (present.empty()) return;
    const Unit& unit = at(w.units, at(present, r.index(sizeOf(present))));
    const Id officer = at(unit.crew, r.index(sizeOf(unit.crew)));
    Person& p = at(w.people, officer);
    if (p.status != PersonStatus::Active) return;
    Member& m = member(officer);
    Agency& ag = at(w.agencies, unit.agency);
    Institution& i = institution(ag);
    const double restraint = s.effectOf(ag, Policy::ForceRestraint);

    // The officer answers with the mildest means that seems enough. Restraint, training and support make that milder.
    const double pressure = inc.severity * (1.25 - 0.5 * restraint) - 0.25 * m.qualification;
    static constexpr Category mild[] = {Category::IrritantSpray, Category::Baton, Category::ConductedDevice};
    static constexpr Category firm[] = {Category::Carbine, Category::Sidearm, Category::ConductedDevice};
    Id tool = kNo, shield = kNo;
    double protection = 0;
    bool camera = false, aid = false;
    const auto find = [&](Category c) -> Id {
        for (Id k : m.items)
            if (at(e.models, at(e.items, k).model).category == c && at(e.items, k).status == ItemStatus::InService) return k;
        return kNo;
    };
    if (pressure > 0.3)
        for (Category c : pressure > 0.72 ? firm : mild)
            if (tool == kNo) tool = find(c);
    for (Category c : {Category::SpecialistArmour, Category::BodyArmour, Category::Shield, Category::Helmet})
        if (const Id k = find(c); k != kNo) {
            const double part = (c == Category::Helmet   ? 0.18
                                 : c == Category::Shield ? 0.3
                                                         : 0.55) *
                                at(e.models, at(e.items, k).model).quality * (0.4 + 0.6 * at(e.items, k).condition);
            protection = 1 - (1 - protection) * (1 - part);
            if (shield == kNo) shield = k;
        }
    if (const Id k = find(Category::BodyCamera); k != kNo) camera = at(e.items, k).condition > 0.25;
    for (Id c : unit.crew)
        for (Id k : member(c).items)
            aid |= at(e.models, at(e.items, k).model).category == Category::MedicalKit && at(e.items, k).condition > 0.15;

    physics::Contact q;
    q.threat = clamp01(inc.severity * 1.1);
    q.control = tool == kNo
                    ? 0.5 * m.qualification
                    : at(e.models, at(e.items, tool).model).quality * at(e.items, tool).condition * (0.4 + 0.6 * m.qualification);
    q.protection = protection;
    q.fortune = r.uniform();
    const physics::ContactResult out = physics::resolve(q);

    Encounter v;
    v.seq = ++e.encounterSeq;
    v.t = w.now;
    v.incident = inc.id;
    v.unit = unit.id;
    v.person = officer;
    v.item = tool;
    v.tool = tool == kNo ? "none" : kCategoryNames[static_cast<int>(at(e.models, at(e.items, tool).model).category)];
    v.harm = out.harm;
    v.absorbed = out.absorbed;
    v.x = at(w.nodes, inc.node).x;
    v.y = at(w.nodes, inc.node).y;
    v.treated = aid && out.harm > 0.08;
    ++m.contacts;
    // Protection that worked is worn by it; so are tools.
    if (shield != kNo && out.absorbed > 0.02) {
        Item& x = at(e.items, shield);
        x.condition = std::max(0.02, x.condition - 0.6 * out.absorbed);
    }
    if (tool != kNo) {
        Item& x = at(e.items, tool);
        x.condition = std::max(0.02, x.condition - (v.tool == "irritant_spray" ? 0.3 : 0.015));
    }
    const double roughness = (tool == kNo       ? 0.12
                              : pressure > 0.72 ? 0.6
                                                : 0.35) *
                             (1.25 - 0.6 * restraint) * (1.2 - 0.5 * m.qualification);
    v.subjectHurt = r.chance(roughness * 0.5);
    const std::string where = at(w.districts, inc.district).name;
    v.text = p.name +
             (tool == kNo ? " calms a confrontation without equipment"
                          : " resolves a confrontation using a " + at(e.models, at(e.items, tool).model).name) +
             " in " + where +
             (out.harm > 0.12       ? "; injured"
              : out.absorbed > 0.05 ? "; protective equipment holds"
                                    : "") +
             (v.treated ? ", treated at the scene" : "") + ".";
    e.encounters.push_back(v);
    if (e.encounters.size() > kEncounters) e.encounters.erase(e.encounters.begin());

    inc.severity = clamp01(inc.severity + (out.harm > 0.12 ? 0.03 : -0.05 - 0.05 * q.control));
    const Id incident = inc.id, edge = inc.edge, agency = ag.id;
    if (out.harm > 0.02) hurt(officer, out.harm, aid, &inc);
    if (v.subjectHurt) {
        i.harm += 1;
        // A recording settles what happened, in either direction.
        const double wrong = clamp01(0.25 + 0.8 * (roughness - 0.25) + 0.5 * (0.75 - p.integrity) + r.normal(0, 0.12));
        if (r.chance(0.35 + 0.4 * wrong))
            openCase("use_of_force", agency, officer, clamp01(0.25 + 0.6 * roughness),
                     camera ? (wrong > 0.4 ? 0.85 : 0.12) : wrong,
                     "A person hurt during an incident in " + where + " complains about " + p.name +
                         (camera ? "; body-camera footage exists." : "; there is no recording."));
    }
    // Surroundings suffer too, and are repaired by the normal recovery process.
    const double breakage = r.uniform();
    if (breakage < 0.12 && edge != kNone) s.addDamage(TargetKind::Prop, edge, 0.2 + 2 * breakage, incident);
}

double Establishment::protectionOf(Id person) {
    double through = 1;
    for (Id k : member(person).items) {
        const Item& x = at(e.items, k);
        const Category c = at(e.models, x.model).category;
        const double part = c == Category::Helmet                                          ? 0.18
                            : c == Category::Shield                                        ? 0.3
                            : c == Category::BodyArmour || c == Category::SpecialistArmour ? 0.55
                                                                                           : 0;
        if (x.status == ItemStatus::InService) through *= 1 - part * at(e.models, x.model).quality * (0.4 + 0.6 * x.condition);
    }
    return 1 - through;
}

bool Establishment::recorded(Id person) {
    for (Id k : member(person).items)
        if (at(e.models, at(e.items, k).model).category == Category::BodyCamera && at(e.items, k).condition > 0.25) return true;
    return false;
}

/// `firm`: against a grave danger, or one that is too far away for anything else than a firearm or a launcher.
Id Establishment::meansOf(Id person, bool firm, bool grave) {
    Id found = kNo, launcher = kNo;
    int best = 99;
    for (Id k : member(person).items) {
        if (at(e.items, k).status != ItemStatus::InService) continue;
        const Category c = at(e.models, at(e.items, k).model).category;
        if (c == Category::ConductedDevice && !firm) return k;
        if (c == Category::LessLethalLauncher) launcher = k;
        // The long one that the work was trained with, and otherwise the sidearm.
        static constexpr int first[] = {3, 1, 0, 9, 2};
        if (isFirearm(c) && c != Category::PrecisionRifle && first[static_cast<int>(c)] < best)
            best = first[static_cast<int>(c)], found = k;
    }
    return launcher != kNo && !(firm && grave) ? launcher : found;
}

bool Establishment::firearm(Id item) const {
    const Category c = at(e.models, at(e.items, item).model).category;
    return isFirearm(c);
}

std::string Establishment::toolOf(Id item) const {
    return kCategoryNames[static_cast<int>(at(e.models, at(e.items, item).model).category)];
}

double Establishment::used(Id person, Id item, const Incident& inc, double x, double y, const std::string& text) {
    Member& m = member(person);
    Item& i = at(e.items, item);
    Encounter v;
    v.seq = ++e.encounterSeq;
    v.t = w.now;
    v.incident = inc.id;
    v.unit = at(w.people, person).unit;
    v.person = person;
    v.item = item;
    v.tool = kCategoryNames[static_cast<int>(at(e.models, i.model).category)];
    v.x = x, v.y = y;
    v.text = text;
    e.encounters.push_back(v);
    if (e.encounters.size() > kEncounters) e.encounters.erase(e.encounters.begin());
    ++m.contacts;
    const double effect = at(e.models, i.model).quality * i.condition * (0.4 + 0.6 * m.qualification);
    i.condition = std::max(0.02, i.condition - 0.015);
    return effect;
}

void Establishment::hurt(Id person, double harm, bool aid, const Incident* inc) {
    Member& m = member(person);
    Person& p = at(w.people, person);
    m.health = std::max(0.05, m.health - harm);
    if (harm <= 0.12 || p.status != PersonStatus::Active) return;
    ++m.injuries;
    p.status = PersonStatus::Injured;
    p.statusUntil = w.now + static_cast<SimTime>(physics::recoveryDays(harm, aid) * kDay);
    s.schedule(p.statusUntil, EventType::PersonRecovered, person);
    if (s.minds()) { // the wound heals; what it does to general health and to the memory lasts longer
        Officer& mind = s.mind(person);
        mind.health = clamp01(mind.health - 0.6 * harm);
        s.remember(person, MemoryKind::Injury, -0.8, 0.9, kNone, inc ? inc->district : kNone,
                   inc ? static_cast<int>(s.situationOf(*inc)) : -1);
    }
    s.log(LogCategory::Agency, 1,
          p.name + " of the " + at(w.agencies, p.agency).shortName + " is injured on duty" +
              (aid ? " and treated at the scene." : "."),
          p.agency);
}

std::string Establishment::impact(Id person, int kind, double x) {
    if (person < 0 || person >= sizeOf(w.people) || at(w.people, person).status >= PersonStatus::Retired) return "unknown person";
    if (kind < 0 || kind > 2) return "unknown kind of impact";
    if (!(x >= 0 && x <= 1)) return "severity must be between 0 and 1";
    if (x < 0.05) return "too slight to record";
    double protection = 0;
    for (Id k : member(person).items) {
        Item& i = at(e.items, k);
        const ItemModel& m = at(e.models, i.model);
        if (i.status != ItemStatus::InService) continue;
        if (m.category == Category::Helmet || m.category == Category::BodyArmour || m.category == Category::SpecialistArmour)
            protection = std::max(protection, m.quality * i.condition);
        i.condition = std::max(0.02, i.condition - 0.08 * x); // what is worn takes knocks as well
    }
    const Person& p = at(w.people, person);
    Encounter v;
    v.seq = ++e.encounterSeq;
    v.t = w.now;
    v.person = person;
    v.unit = p.unit;
    v.tool = "none";
    v.harm = physics::impactHarm(kind, x, protection);
    v.absorbed = physics::impactHarm(kind, x, 0) - v.harm;
    Id node = p.unit == kNone ? kNone : at(w.units, p.unit).node;
    if (node == kNone) node = at(w.buildings, at(w.agencies, p.agency).facilities[0]).node;
    v.x = at(w.nodes, node).x;
    v.y = at(w.nodes, node).y;
    static constexpr const char* what[] = {" falls", " is struck in a collision", " is hit by debris"};
    v.text = p.name + what[kind] + ".";
    e.encounters.push_back(v);
    if (e.encounters.size() > kEncounters) e.encounters.erase(e.encounters.begin());
    hurt(person, v.harm, false);
    return {};
}

void Establishment::openCase(const std::string& kind, Id agency, Id person, double severity, double merit,
                             const std::string& text, Id item) {
    Case c;
    c.id = sizeOf(e.cases);
    c.kind = kind;
    c.agency = agency;
    c.person = person;
    c.item = item;
    c.severity = clamp01(severity);
    c.merit = clamp01(merit);
    c.text = text;
    c.opened = w.now;
    c.next = w.now + kWeek;
    // Serious matters go to the independent commission. Others stay with a professional standards division where one exists.
    if (c.severity < 0.55)
        for (Id d : divisionsOf(agency))
            if (at(e.divisions, d).kind == DivisionKind::ProfessionalStandards &&
                at(e.divisions, d).status == DivisionStatus::Active)
                c.reviewer = d;
    if (person != kNo) ++at(w.people, person).complaints;
    e.cases.push_back(std::move(c));
}

void Establishment::casesDay() {
    Rng& r = e.contact;
    for (Id k = 0; k < sizeOf(e.cases); ++k) {
        Case& c = at(e.cases, k);
        if (c.stage == CaseStage::Closed || w.now < c.next) continue;
        Agency& ag = at(w.agencies, c.agency);
        Institution& i = institution(ag);
        const bool internal = c.reviewer != kNo && at(e.divisions, c.reviewer).status == DivisionStatus::Active;
        const double pace = internal ? 1.2 - 0.6 * at(e.divisions, c.reviewer).readiness
                                     : 1.6 - w.oversight.funding; // the commission is as fast as its funding allows
        const auto close = [&](bool upheld, const std::string& outcome) {
            c.stage = CaseStage::Closed;
            c.closed = w.now;
            c.upheld = upheld;
            c.outcome = outcome;
        };
        if (c.stage == CaseStage::Lodged) {
            c.stage = CaseStage::Screened;
            c.next = w.now + static_cast<SimTime>(10 * pace) * kDay;
        } else if (c.stage == CaseStage::Screened) {
            if (c.merit + r.normal(0, 0.1) < 0.3) {
                close(false, "Closed at screening: the available evidence does not support it.");
                continue;
            }
            c.stage = CaseStage::Review;
            c.next = w.now + static_cast<SimTime>((20 + 40 * c.severity) * pace) * kDay;
        } else if (c.stage == CaseStage::Review) {
            // An internal reviewer in a poor culture tends to protect colleagues.
            const double bias = internal ? 0.5 * std::max(0.0, 0.6 - ag.culture) : 0;
            if (!r.chance(clamp01(1.15 * c.merit - bias))) {
                close(false, "Not upheld after an administrative review.");
                continue;
            }
            if (c.person != kNo && c.severity > 0.5) {
                c.stage = CaseStage::Hearing;
                c.next = w.now + 30 * kDay;
                continue;
            }
            close(true, c.person == kNo ? "Upheld: the agency apologises and changes its procedures."
                                        : "Upheld: advice and retraining.");
            if (c.person != kNo) member(c.person).qualification = clamp01(member(c.person).qualification + 0.03);
        } else {
            Person& p = at(w.people, c.person);
            const bool grave = c.severity > 0.72 && c.merit > 0.6;
            if (grave && p.official == kNone && p.unit == kNone && p.status < PersonStatus::Retired) {
                p.status = PersonStatus::Dismissed;
                s.leaveService(p);
                ++ag.stats.left;
                ++ag.monthStats.left;
                close(true, "Upheld at a hearing: dismissed from the service.");
            } else if (p.status == PersonStatus::Active && p.unit == kNone) {
                p.status = PersonStatus::Suspended;
                p.statusUntil = w.now + 21 * kDay;
                s.schedule(p.statusUntil, EventType::PersonRecovered, p.id);
                close(true, "Upheld at a hearing: suspended for three weeks.");
            } else {
                close(true, "Upheld at a hearing: a written warning.");
            }
        }
        if (c.stage == CaseStage::Closed && c.upheld) {
            if (c.person != kNo) i.sustained += 0.5 + c.severity; // conduct, as opposed to a poor service
            ag.reputation = clamp01(ag.reputation - 0.012 * c.severity);
            // Facing a member's fault helps a little, up to a point; a habit of faults is not made good this way.
            if (c.person != kNo) ag.culture += 0.004 * std::max(0.0, 0.8 - ag.culture);
            s.log(LogCategory::Accountability, c.severity > 0.5 ? 1 : 0,
                  c.text + (c.similar ? " " + std::to_string(c.similar) + " similar complaints. " : " ") + c.outcome, ag.id);
        }
    }
}

/// The commission looks at twelve dimensions together. It has no single grade, and one good number cannot hide a bad one.
void Establishment::annualReview(Agency& ag, bool extraordinary) {
    Institution& i = institution(ag);
    Review v;
    v.t = w.now;
    v.chief = ag.positions[0].holder;
    v.scores = i.scores;
    std::vector<std::pair<double, int>> order;
    for (int k = 0; k < kMeasures; ++k) order.push_back({at(i.scores, k), k});
    std::sort(order.begin(), order.end());
    const auto name = [](int k) {
        std::string t = kMeasureNames[k];
        std::replace(t.begin(), t.end(), '_', ' ');
        return t;
    };
    const Scores* before = i.reviews.empty() ? nullptr : &i.reviews.back().scores;
    v.finding = std::string(extraordinary ? "Extraordinary review. " : "Annual review. ") +
                "Strongest: " + name(order.back().second) + " (" + band(order.back().first) +
                "). Weakest: " + name(order[0].second) + " (" + band(order[0].first) + ") and " + name(order[1].second) + " (" +
                band(order[1].first) + ").";
    if (before) {
        double most = 0;
        int which = 0;
        for (int k = 0; k < kMeasures; ++k)
            if (const double change = at(i.scores, k) - at(*before, k); std::abs(change) > std::abs(most))
                most = change, which = k;
        if (std::abs(most) > 0.05)
            v.finding += " Largest change since the last review: " + name(which) + (most > 0 ? " improved." : " declined.");
    }
    double suspicious = 0;
    for (const auto& o : e.orders)
        if (o.agency == ag.id && w.now - o.proposed < kDaysPerYear * kDay && o.approver != kNo &&
            official(o.approver).integrity < 0.62 && o.supplier == o.approver % sizeOf(e.suppliers) &&
            o.status == OrderStatus::Delivered)
            suspicious += o.paid;
    if (suspicious > 40000) {
        v.finding += " Auditors question why so many orders went to the same supplier.";
        i.sustained += 1;
        ag.reputation = clamp01(ag.reputation - 0.02);
    }
    for (double& x : i.funds) // an overdrawn account is settled from the general balance
        if (x < 0) ag.balance += x, x = 0;
    if (!extraordinary)
        for (auto& u : e.suppliers) u.solvent = true;
    s.log(LogCategory::Accountability, 1, "Independent review of the " + ag.shortName + ": " + v.finding, ag.id);
    if (v.chief != kNo) {
        double mean = 0;
        for (double x : i.scores) mean += x / kMeasures;
        s.remember(official(v.chief), "annual_review", 2.4 * (mean - 0.55), 0.6);
    }
    i.reviews.push_back(std::move(v));
}

} // namespace metro::est
