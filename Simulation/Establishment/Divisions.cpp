// SPDX-License-Identifier: Apache-2.0
// Specialist divisions: founding, staffing, command, weekly work and readiness. Commanders run them; nobody above the chief
// chooses their members.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"

#include <algorithm>
#include <cmath>

namespace metro::est {

namespace {
constexpr size_t kNotes = 24;
void drop(std::vector<Id>& v, Id x) { v.erase(std::remove(v.begin(), v.end(), x), v.end()); }
bool general(DivisionKind k) { return k == DivisionKind::GeneralPatrol; }
} // namespace

void Establishment::note(Division& d, const std::string& text) {
    d.history.push_back(stamp() + text);
    if (d.history.size() > kNotes) d.history.erase(d.history.begin());
}

Member& Establishment::member(Id person) {
    if (sizeOf(e.members) < sizeOf(w.people)) e.members.resize(w.people.size());
    return at(e.members, person);
}

std::vector<Id> Establishment::divisionsOf(Id agency) const {
    std::vector<Id> v;
    for (const auto& d : e.divisions)
        if (d.agency == agency && d.status != DivisionStatus::Dissolved) v.push_back(d.id);
    return v;
}

void Establishment::seed() {
    Rng root{w.seed ^ 0x65737461626c6973ull};
    e = State{};
    e.people.state = root.next();
    e.plans.state = root.next();
    e.supply.state = root.next();
    e.contact.state = root.next();
}

bool Establishment::eligible(const Agency& ag, DivisionKind k) const {
    if (static_cast<int>(k) >= kinds()) return false;
    const Capability c = facts(k).needs;
    if (c != Capability::Count && !ag.can[idx(c)]) return false;
    if (k == DivisionKind::SearchRescue)
        return ag.can[idx(Capability::Fire)] || ag.can[idx(Capability::Marine)] || ag.can[idx(Capability::Patrol)];
    if (k == DivisionKind::PublicOrder || k == DivisionKind::Negotiation || k == DivisionKind::Canine ||
        k == DivisionKind::AirSupport || k == DivisionKind::Traffic) { // only for services that answer the public's calls
        bool claims = false;
        for (const auto& j : ag.jurisdiction)
            for (const auto& i : j.incidents) claims |= relevance(k, i) >= 0.5;
        return claims;
    }
    return true;
}

int Establishment::generalists(const Agency& ag) const {
    int n = 0;
    for (const auto& d : e.divisions)
        if (d.agency == ag.id && general(d.kind) && d.status != DivisionStatus::Dissolved) n += sizeOf(d.members);
    return n;
}

bool Establishment::owns(const Agency& ag, int vehicle) const {
    return std::any_of(ag.vehicles.begin(), ag.vehicles.end(), [&](Id v) {
        return static_cast<int>(at(w.vehicles, v).kind) == vehicle && at(w.vehicles, v).status != VehicleStatus::WrittenOff;
    });
}

void Establishment::extendCatalogue() {
    if (!modern()) return;
    for (auto& m : specialistModels())
        if (std::none_of(e.models.begin(), e.models.end(), [&](const ItemModel& x) { return x.key == m.key; }))
            e.models.push_back(std::move(m));
}

void Establishment::found() {
    e.schema = kSchema;
    e.models = defaultModels();
    extendCatalogue();
    for (const auto& m : w.scenario.equipment) { // a scenario may change a model or add its own
        const auto same = std::find_if(e.models.begin(), e.models.end(), [&](const ItemModel& x) { return x.key == m.key; });
        if (same != e.models.end())
            *same = m;
        else
            e.models.push_back(m);
    }
    e.suppliers = w.scenario.suppliers.empty() ? defaultSuppliers() : w.scenario.suppliers;
    e.members.resize(w.people.size());
    e.vehicleDivision.assign(w.vehicles.size(), kNo);
    e.agencies.assign(w.agencies.size(), {});

    for (Id a = 0; a < sizeOf(w.agencies); ++a) {
        Agency& ag = at(w.agencies, a);
        Institution& i = institution(ag);
        using C = Capability;
        for (C c : {C::Patrol, C::Tactical, C::Protective, C::Corrections, C::Border, C::Investigation})
            i.armed |= ag.can[idx(c)];
        const Id chief = ag.positions[0].holder;
        if (chief != kNo && a < sizeOf(w.scenario.agencies)) { // a designer may describe the first chief
            const AgencyDef& def = at(w.scenario.agencies, a);
            if (const int p = indexOfName(kPhilosophyNames, def.chiefPhilosophy); p >= 0) {
                profile(chief).philosophy = static_cast<Philosophy>(p);
                profile(chief).proposal = facts(static_cast<Philosophy>(p)).pledge;
            }
            for (const auto& [key, value] : def.chiefAttributes)
                if (const int k = indexOfName(kAttributeNames, key); k >= 0)
                    attribute(static_cast<Attribute>(k), chief) = clamp01(value);
        }
        const Philosophy style = chief == kNo ? Philosophy::Traditionalist : profile(chief).philosophy;
        i.stability = e.plans.range(0.62, 0.78);
        // The service carries the habits of its past; the present chief is only the latest influence.
        double total = 0;
        for (double& x : i.ethos) x = e.plans.range(0.3, 1), total += x;
        for (double& x : i.ethos) x = 0.8 * x / total;
        at(i.ethos, static_cast<Id>(style)) += 0.2;
        i.split = {0.25, 0.30, 0.25, 0.20};
        i.funds = {income(ag) * 0.25, income(ag) * 0.06, income(ag) * 0.05, income(ag) * 0.03};
        i.trainingStandard = e.plans.range(0.42, 0.58);

        // Divisions the service starts with: general duty, then the specialisms its mandate asks for most, as far as staff allow.
        createDivision(ag, DivisionKind::GeneralPatrol, true);
        std::vector<std::pair<double, int>> wish;
        for (int k = 1; k < kDivisionKinds; ++k) {
            const DivisionKind kind = static_cast<DivisionKind>(k);
            if (!eligible(ag, kind)) continue;
            double value = 0;
            for (const auto& j : ag.jurisdiction)
                for (const auto& t : j.incidents) value += (j.primary ? 1 : 0.3) * relevance(kind, t);
            if (kind == DivisionKind::Protection && ag.can[idx(C::Protective)]) value += 3;
            if (kind == DivisionKind::Marine) value += 3;
            if (kind == DivisionKind::EmergencyResponse) value += 1.2;
            if (kind == DivisionKind::Investigations && !ag.can[idx(C::Patrol)]) value += 3;
            if (modern() && (k >= kFirstDivisionKinds || kind == DivisionKind::Negotiation)) // where there is a vehicle for it
                value += owns(ag, vehicleFor(kind, true)) ? 2.5 : k >= kFirstDivisionKinds ? -3 : 0;
            wish.push_back({-(value - facts(kind).overhead / 900 + e.plans.normal(0, 0.15)), k});
        }
        std::sort(wish.begin(), wish.end());
        int spare = ag.authorisedStrength / 2 - 3;
        for (const auto& [value, k] : wish) {
            const DivisionKind kind = static_cast<DivisionKind>(k);
            if (-value < 0.8 || spare < facts(kind).minimum) continue;
            const int posts = std::max(facts(kind).minimum, ag.authorisedStrength / 14);
            spare -= posts;
            at(e.divisions, createDivision(ag, kind, true)).establishment = posts;
        }
        // Every team has its least first. With what is left, those that must be able to come at any hour grow, one post at a
        // time.
        for (bool more = modern(); more && spare > 0;) {
            more = false;
            for (Id d : divisionsOf(a))
                if (Division& x = at(e.divisions, d); spare > 0 && x.establishment < roundTheClock(x.kind))
                    ++x.establishment, --spare, more = true;
        }
        std::vector<Id> staff;
        for (const auto& p : w.people)
            if (p.agency == a && !s.holdsPost(p)) staff.push_back(p.id);
        const auto own = divisionsOf(a);
        for (size_t d = 1; d < own.size(); ++d) draft(at(e.divisions, own[d]), at(e.divisions, own[d]).establishment);
        for (Id p : staff)
            if (member(p).division == kNo) join(own[0], p);
        for (Id p : staff) {
            const Person& q = at(w.people, p);
            member(p).qualification =
                clamp01(0.25 + 0.35 * q.skill + 0.012 * std::min(q.experience, 20.0) + e.people.normal(0, 0.05));
        }
        shareVehicles(ag);
        for (Id d : own)
            if (const Id c = commanderFor(ag, at(e.divisions, d)); c != kNo) appointCommander(at(e.divisions, d), c);

        // Equipment already in use, of mixed age.
        for (Id d : own) {
            const auto needs = loadout(at(e.divisions, d).kind, i.armed, modern());
            const auto crew = at(e.divisions, d).members;
            for (const auto& n : needs) {
                const int count = n.perMember >= 1
                                      ? sizeOf(crew)
                                      : std::max(1, static_cast<int>(std::ceil(n.perMember * static_cast<double>(crew.size()))));
                int cheapest = -1;
                for (int m = 0; m < sizeOf(e.models); ++m)
                    if (at(e.models, m).category == n.category &&
                        (cheapest < 0 || at(e.models, m).cost < at(e.models, cheapest).cost))
                        cheapest = m;
                if (cheapest < 0) continue;
                if (modern()) { // every service has bought its own over the years
                    const bool selective = facts(at(e.divisions, d).kind).selective;
                    std::vector<int> choice;
                    for (int m = 0; m < sizeOf(e.models); ++m)
                        if (at(e.models, m).category == n.category && (at(e.models, m).authorisation < 2 || selective))
                            choice.push_back(m);
                    if (!choice.empty()) cheapest = choice[static_cast<size_t>(a + (selective ? 1 : 0)) % choice.size()];
                }
                for (int k = 0; k < count; ++k) {
                    if (!e.supply.chance(0.88)) continue;
                    const Id item = createItem(cheapest, ag, e.supply.range(0.35, 1.0));
                    const double age = e.supply.range(0, 0.6) * at(e.models, cheapest).durability;
                    at(e.items, item).acquired = -static_cast<SimTime>(age * kDaysPerYear) * kDay;
                    at(e.items, item).division = d;
                    if (k < sizeOf(crew)) hand(item, crew[static_cast<size_t>(k)]);
                }
            }
        }
        for (Id d : own) refresh(at(e.divisions, d));
        score(ag);
        if (chief != kNo) i.chiefs.push_back({chief, 0, -1, false, "in office at the start", i.scores, {}});
        if (chief != kNo && w.now > 0) i.chiefs.back().from = ag.positions[0].since;
    }
}

void Establishment::upgrade() {
    seed();
    e.profiles.clear();
    for (Id i = 0; i < sizeOf(w.officials); ++i) makeProfile(i);
    found();
}

Id Establishment::createDivision(Agency& ag, DivisionKind kind, bool established) {
    Division d;
    d.id = sizeOf(e.divisions);
    d.agency = ag.id;
    d.kind = kind;
    d.name = facts(kind).title;
    if (general(kind) && !ag.can[idx(Capability::Patrol)])
        d.name = ag.can[idx(Capability::Fire)] ? "Station Operations" : "General Service";
    d.founded = w.now;
    d.inspected = w.now;
    d.establishment = std::max(facts(kind).minimum, general(kind) ? ag.authorisedStrength / 3 : ag.authorisedStrength / 14);
    d.status = established ? DivisionStatus::Active : DivisionStatus::Forming;
    d.ready = established ? w.now : w.now + static_cast<SimTime>(45 + 110 * facts(kind).difficulty) * kDay;
    note(d, established ? "in service" : "founded; training and equipping begin");
    e.divisions.push_back(std::move(d));
    return e.divisions.back().id;
}

void Establishment::dissolveDivision(Division& d, const std::string& why) {
    const Id agency = d.agency;
    Id base = kNo;
    for (Id x : divisionsOf(agency))
        if (general(at(e.divisions, x).kind)) base = x;
    d.status = DivisionStatus::Dissolved;
    d.dissolved = w.now;
    note(d, "dissolved: " + why);
    const auto people = d.members;
    for (Id p : people) {
        leave(p);
        if (base != kNo) join(base, p);
    }
    if (d.commander != kNo) {
        const Id c = d.commander;
        d.commander = kNo;
        s.remember(official(c), "unit_dissolved", -0.5, 0.7);
        shiftTrust(c, at(w.agencies, agency).positions[0].holder, -0.3);
        profile(c).grievance = clamp01(profile(c).grievance + 0.25);
        if (base != kNo) join(base, official(c).person);
    }
    for (Id v = 0; v < sizeOf(e.vehicleDivision); ++v)
        if (at(e.vehicleDivision, v) == d.id) at(e.vehicleDivision, v) = kNo;
    d.vehicles.clear();
    for (Id i = 0; i < sizeOf(e.items); ++i)
        if (at(e.items, i).division == d.id && at(e.items, i).status <= ItemStatus::Workshop) at(e.items, i).division = kNo;
    shareVehicles(at(w.agencies, agency));
}

void Establishment::join(Id division, Id person) {
    Member& m = member(person);
    if (m.division == division) return;
    leave(person);
    Division& d = at(e.divisions, division);
    m.division = division;
    // Transferable skill: a good officer still has to learn a new trade.
    m.qualification =
        clamp01((0.25 + 0.4 * at(w.people, person).skill) * (1 - 0.45 * facts(d.kind).difficulty) + (general(d.kind) ? 0.1 : 0));
    d.members.push_back(person);
    spreadShifts(d, person);
}

/// Posts with which a team that is on call can crew its vehicle in every shift, with some of its people off.
int Establishment::roundTheClock(DivisionKind kind) const {
    if (kind == DivisionKind::AirSupport && w.aviation.enabled) return 12;
    if (!modern() || (!standby(kind) && kind != DivisionKind::EmergencyResponse)) return 0;
    const int vehicle = vehicleFor(kind, true);
    return vehicle < 0 ? 0 : 3 * crewSize(static_cast<VehicleKind>(vehicle)) + 3;
}

/// Whoever joins a team that is on call takes the shift in which it has the fewest people, so that it can come at any hour.
void Establishment::spreadShifts(const Division& d, Id person) {
    if (!modern() || (!s.onCall(d.kind) && d.kind != DivisionKind::EmergencyResponse)) return;
    std::array<int, 3> n{};
    for (Id p : d.members)
        if (p != person) ++at(n, at(w.people, p).shift);
    at(w.people, person).shift = static_cast<int>(std::min_element(n.begin(), n.end()) - n.begin());
}

void Establishment::leave(Id person) {
    if (person == kNo) return;
    Member& m = member(person);
    const auto carried = m.items;
    for (Id i : carried) stow(i);
    if (m.division == kNo) return;
    Division& d = at(e.divisions, m.division);
    drop(d.members, person);
    if (d.supervisor == person) d.supervisor = kNo;
    m.division = kNo;
}

void Establishment::draft(Division& d, int count) {
    // Volunteers with the right record: able, steady and rested. Selective units look for more experience.
    std::vector<std::pair<double, Id>> pool;
    for (const auto& p : w.people) {
        if (p.agency != d.agency || p.status != PersonStatus::Active || p.official != kNone || s.holdsPost(p)) continue;
        const Id now = member(p.id).division;
        if (now == d.id || (now != kNo && !general(at(e.divisions, now).kind))) continue;
        pool.push_back({-(p.skill + 0.3 * p.morale + (facts(d.kind).selective ? 0.02 : 0.005) * std::min(p.experience, 15.0) +
                          0.25 * p.integrity + (p.branch == branchOf(d.kind) ? 0.6 : 0)),
                        p.id});
    }
    std::sort(pool.begin(), pool.end());
    for (int i = 0; i < std::min<int>(count, sizeOf(pool)); ++i) join(d.id, pool[static_cast<size_t>(i)].second);
}

Id Establishment::commanderFor(Agency& ag, const Division& d) {
    const Id chief = ag.positions[0].holder;
    const double fog = chief == kNo ? 0.1 : 0.18 * (1 - profile(chief).strategy);
    const double loyal = chief == kNo ? 0 : 0.5 * (1 - official(chief).integrity) + 0.3 * (1 - profile(chief).stability);
    const auto busy = [&](Id o) {
        if (official(o).person != kNo && s.holdsPost(at(w.people, official(o).person))) return true;
        for (const auto& x : e.divisions)
            if (x.commander == o && x.status != DivisionStatus::Dissolved) return true;
        return false;
    };
    Id best = kNo;
    double score = -1e9;
    for (Id id = 0; id < sizeOf(w.officials); ++id) {
        const Official& o = official(id);
        if (!o.available || o.agency != ag.id || o.person == kNo || at(w.people, o.person).status != PersonStatus::Active ||
            busy(id))
            continue;
        const Member& m = member(o.person);
        const double x = 0.45 * profile(id).operational + 0.35 * o.leadership + 0.2 * o.crisis +
                         (m.division == d.id ? 0.15 * m.qualification : 0) + loyal * (0.5 * o.loyalty + 0.6 * trust(chief, id)) +
                         e.plans.normal(0, 0.03 + fog);
        if (x > score) score = x, best = id;
    }
    if (best != kNo) return best;
    // Nobody free: the most senior suitable officer is promoted into the officials' group.
    Id senior = kNo;
    double rank = -1;
    for (const auto& p : w.people) {
        if (p.agency != ag.id || p.official != kNone || p.status != PersonStatus::Active) continue;
        const double x = 8 * p.rank + p.experience + 10 * p.skill + (member(p.id).division == d.id ? 6 : 0);
        if (x > rank) rank = x, senior = p.id;
    }
    return senior == kNo ? kNo : s.createOfficial(ag, senior);
}

void Establishment::appointCommander(Division& d, Id id) {
    d.commander = id;
    ++d.commanders;
    const Id person = official(id).person;
    join(d.id, person);
    note(d, official(id).name + " takes command");
    if (w.now > 0) {
        official(id).career.push_back(stamp() + "commander, " + d.name + ", " + at(w.agencies, d.agency).shortName);
        s.remember(official(id), "given_command", 0.5, 0.6);
        s.log(LogCategory::Leadership, 0,
              official(id).name + " takes command of " + d.name + " in the " + at(w.agencies, d.agency).shortName + ".",
              d.agency);
    }
    // A colleague who wanted the post remembers who got it.
    for (Id p : d.members)
        if (const Id rival = at(w.people, p).official; rival != kNone && rival != id && profile(rival).ambition > 0.65)
            shiftTrust(rival, id, -0.2);
}

/// The division that flies. Where the agency has none it is founded, and where it has one that only ever watched it grows.
void Establishment::foundAirSupport(Agency& ag, bool established) {
    Id own = kNo;
    for (Id d : divisionsOf(ag.id))
        if (at(e.divisions, d).kind == DivisionKind::AirSupport) own = d;
    if (divisionsOf(ag.id).empty()) return; // a city without divisions: any crew flies
    if (own == kNo) {
        own = createDivision(ag, DivisionKind::AirSupport, established);
        if (const Id c = commanderFor(ag, at(e.divisions, own)); c != kNo) appointCommander(at(e.divisions, own), c);
    }
    Division& d = at(e.divisions, own);
    d.establishment = std::max(d.establishment, roundTheClock(d.kind));
    draft(d, d.establishment - sizeOf(d.members));
    for (Id p : d.members) spreadShifts(d, p);
    if (established)
        for (Id p : d.members) member(p).qualification = std::max(member(p).qualification, 0.6);
}

void Establishment::shareVehicles(Agency& ag) {
    e.vehicleDivision.resize(w.vehicles.size(), kNo);
    const auto own = divisionsOf(ag.id);
    if (own.empty()) return;
    for (Id d : own) at(e.divisions, d).vehicles.clear();
    std::vector<Id> free;
    for (Id v : ag.vehicles)
        if (at(w.vehicles, v).status != VehicleStatus::WrittenOff)
            free.push_back(v);
        else
            at(e.vehicleDivision, v) = kNo;
    // One vehicle each for divisions whose usual kind is available, then the rest to general duty.
    for (int round = 0; round < 2; ++round)
        for (Id d : own) {
            Division& x = at(e.divisions, d);
            const int kind = x.kind == DivisionKind::AirSupport && w.aviation.enabled ? static_cast<int>(s.helicopterFor(ag))
                                                                                      : vehicleFor(x.kind, modern());
            if (general(x.kind) || kind < 0 || sizeOf(x.members) < (round ? 6 : 1)) continue;
            const auto v =
                std::find_if(free.begin(), free.end(), [&](Id i) { return static_cast<int>(at(w.vehicles, i).kind) == kind; });
            if (v == free.end()) continue;
            x.vehicles.push_back(*v);
            free.erase(v);
        }
    for (Id v : free) at(e.divisions, own[0]).vehicles.push_back(v);
    for (Id d : own)
        for (Id v : at(e.divisions, d).vehicles) at(e.vehicleDivision, v) = d;
}

void Establishment::rosterDay() {
    member(sizeOf(w.people) - 1);
    // People who left hand their equipment back; people without a place are given one.
    for (Id p = 0; p < sizeOf(w.people); ++p) {
        const Person& q = at(w.people, p);
        Member& m = member(p);
        const bool gone =
            q.status >= PersonStatus::Retired || (m.division != kNo && at(e.divisions, m.division).agency != q.agency);
        if (gone) {
            if (m.division != kNo || !m.items.empty()) leave(p);
            if (q.status >= PersonStatus::Retired) continue;
        }
        if (m.health < 1) m.health = std::min(1.0, m.health + (q.status == PersonStatus::Injured ? 0.012 : 0.02));
        if (m.division != kNo || q.status != PersonStatus::Active || s.holdsPost(q)) continue;
        // The chief's recruitment priority first, then the division with the largest gap.
        const Institution& i = at(e.agencies, q.agency);
        Id best = kNo;
        double gap = -1e9;
        for (Id d : divisionsOf(q.agency)) {
            const Division& x = at(e.divisions, d);
            double g = static_cast<double>(x.establishment - sizeOf(x.members)) / x.establishment;
            if (static_cast<int>(x.kind) == i.recruitFocus) g += 1;
            if (facts(x.kind).selective && q.experience < 3) g -= 0.8;
            if (general(x.kind)) g += 0.25;
            if (branchOf(x.kind) == q.branch) g += 0.3;
            if (g > gap) gap = g, best = d;
        }
        if (best != kNo) join(best, p);
    }
}

void Establishment::divisionsDay() {
    for (Id k = 0; k < sizeOf(e.divisions); ++k) {
        if (at(e.divisions, k).status == DivisionStatus::Dissolved) continue;
        Agency& ag = at(w.agencies, at(e.divisions, k).agency);
        {
            Division& d = at(e.divisions, k);
            if (d.commander != kNo) {
                const Official& c = official(d.commander);
                if (!c.available || c.agency != d.agency || c.person == kNo ||
                    at(w.people, c.person).status >= PersonStatus::Retired) {
                    note(d, c.name + " is no longer in command");
                    d.commander = kNo;
                }
            }
            if (d.supervisor == kNo || at(w.people, d.supervisor).status != PersonStatus::Active) {
                d.supervisor = kNo; // the ablest sergeant, or failing that the most experienced member
                double best = -1;
                for (Id p : d.members) {
                    const Person& q = at(w.people, p);
                    const double x = (q.rank == 1 ? 1 : 0) + q.skill + 0.5 * q.integrity;
                    if (q.official == kNone && q.status == PersonStatus::Active && x > best) best = x, d.supervisor = p;
                }
            }
        }
        // The chief fills a vacant command at the weekly meeting.
        if (at(e.divisions, k).commander == kNo && today() % 7 == at(e.divisions, k).agency % 7 &&
            ag.positions[0].holder != kNo) {
            const Id c = commanderFor(ag, at(e.divisions, k));
            if (c != kNo) appointCommander(at(e.divisions, k), c);
        }
        Division& d = at(e.divisions, k);
        if (d.status == DivisionStatus::Forming && w.now >= d.ready) {
            if (sizeOf(d.members) >= facts(d.kind).minimum && d.commander != kNo && d.equipment > 0.4) {
                d.status = DivisionStatus::Active;
                note(d, "declared operational");
                s.log(LogCategory::Agency, 1, d.name + " of the " + ag.shortName + " is declared operational.", ag.id);
            } else {
                d.ready = w.now + 21 * kDay; // still short of people, a commander or equipment
            }
        }
        if ((today() + k) % 7 == 0) commanderWeek(d);
    }
}

void Establishment::refresh(Division& d) {
    double train = 0, kit = 0;
    int fit = 0, vans = 0;
    for (Id p : d.members) {
        Member& m = member(p);
        m.kit = kitOf(p);
        train += m.qualification;
        kit += m.kit;
        fit += at(w.people, p).status == PersonStatus::Active;
    }
    const double n = std::max(1, sizeOf(d.members));
    d.training = train / n;
    // Shared equipment counts for the whole division, whoever carries it.
    d.equipment = kit / n;
    for (Id v : d.vehicles) vans += at(w.vehicles, v).status <= VehicleStatus::InUse;
    const double fill = clamp01(static_cast<double>(fit) / d.establishment);
    const double wheels = facts(d.kind).vehicle < 0 ? 1
                          : d.vehicles.empty()      ? 0.4
                                                    : clamp01(0.4 + 0.6 * vans / static_cast<double>(d.vehicles.size()));
    const double command = d.commander == kNo ? 0.2
                                              : 0.5 * profile(d.commander).operational + 0.3 * official(d.commander).leadership +
                                                    0.2 * official(d.commander).crisis;
    d.readiness = clamp01((0.28 * fill + 0.37 * d.training + 0.27 * d.equipment + 0.08 * wheels) * (0.72 + 0.5 * command) *
                          (0.85 + 0.2 * at(e.agencies, d.agency).stability)) *
                  (d.status == DivisionStatus::Forming ? 0.35 : 1);
}

void Establishment::commanderWeek(Division& d) {
    Institution& i = at(e.agencies, d.agency);
    if (d.members.empty()) return refresh(d);
    const double n = sizeOf(d.members);
    double morale = 0;
    for (Id p : d.members) morale += at(w.people, p).morale / n;
    // Skill comes with practice and fades without it; hard trades fade faster.
    for (Id p : d.members) {
        Member& m = member(p);
        m.qualification =
            clamp01(m.qualification + 0.009 * (1 - m.qualification) - 0.004 * facts(d.kind).difficulty * m.qualification);
    }
    if (d.commander == kNo) {
        d.focus = "waiting for a commander";
        for (Id p : d.members) at(w.people, p).morale = clamp01(at(w.people, p).morale - 0.004);
        return refresh(d);
    }
    // The commander weighs what the division lacks against what the commander is good at and cares about.
    const Official& o = official(d.commander);
    const Profile& c = profile(d.commander);
    enum Work { Train, Equip, Wellbeing, Inspect, Recruit, Casework };
    static constexpr const char* names[] = {"training", "equipment", "wellbeing", "inspection", "recruitment", "casework"};
    const double overdue = clamp01(static_cast<double>(w.now - d.inspected) / (90.0 * kDay));
    const double vacancy = clamp01(1 - n / d.establishment);
    std::array<double, 6> u{(1 - d.training) * (0.45 + 0.8 * o.leadership) + 0.25 * (i.trainingStandard - 0.5),
                            (1 - d.equipment) * (0.35 + 0.8 * c.operational),
                            (1 - morale) * (0.35 + 0.5 * o.traits[3] + 0.4 * c.community),
                            overdue * (0.15 + 0.6 * o.traits[1] + 0.35 * c.finance),
                            vacancy * (0.5 + 0.5 * c.ambition),
                            0.22 + 0.25 * c.risk};
    for (double& x : u) x += e.plans.normal(0, 0.03);
    const size_t choice = static_cast<size_t>(std::max_element(u.begin(), u.end()) - u.begin());
    d.focus = names[choice];
    const double skill = 0.45 + 0.6 * o.leadership + 0.3 * c.operational;
    switch (choice) {
    case Train: {
        const double cost = 70 * n * (0.5 + i.trainingStandard) * (facts(d.kind).selective ? 1.6 : 1);
        double& fund = i.funds[static_cast<size_t>(Account::Training)];
        const double paid = clamp01(fund / cost);
        fund -= paid * cost;
        i.spent[static_cast<size_t>(Account::Training)] += paid * cost;
        for (Id p : d.members) {
            Member& m = member(p);
            m.qualification = clamp01(m.qualification + (0.012 + 0.03 * paid * (0.5 + i.trainingStandard)) * skill *
                                                            (1.05 - m.qualification) * (1 - 0.3 * facts(d.kind).difficulty));
            Person& q = at(w.people, p);
            q.skill = clamp01(q.skill + 0.0012 * paid * skill * (1 - q.skill));
        }
        break;
    }
    case Equip: // a sharper look at what is missing; the order itself goes through procurement
        for (Id p : d.members)
            for (Id it : member(p).items)
                if (Item& x = at(e.items, it); x.condition < 0.75) x.condition = std::min(0.8, x.condition + 0.02 * skill);
        break;
    case Wellbeing:
        for (Id p : d.members) {
            Person& q = at(w.people, p);
            q.morale = clamp01(q.morale + 0.012 * skill);
            q.fatigue = std::max(0.0, q.fatigue - 0.04 * skill);
        }
        break;
    case Inspect:
        inspect(d);
        break;
    case Recruit:
        if (generalists(at(w.agencies, d.agency)) > at(w.agencies, d.agency).authorisedStrength * 0.3 && !general(d.kind) &&
            vacancy > 0)
            draft(d, 1);
        break;
    default: // casework: experience on the job
        for (Id p : d.members) at(w.people, p).skill = clamp01(at(w.people, p).skill + 0.0005);
        break;
    }
    // Whatever the commander prefers, regulations force an inspection in the end.
    if (choice != Inspect && w.now - d.inspected > 150 * kDay) inspect(d);
    refresh(d);
}

bool Establishment::seated(Id person, Id vehicle) const {
    return vehicle < sizeOf(e.vehicleDivision) && person < sizeOf(e.members) && at(e.vehicleDivision, vehicle) != kNo &&
           at(e.members, person).division == at(e.vehicleDivision, vehicle);
}

/// The department whose work a division does.
Branch Establishment::branchOf(DivisionKind k) {
    switch (k) {
    case DivisionKind::Investigations:
    case DivisionKind::Cybercrime:
    case DivisionKind::FinancialCrime:
    case DivisionKind::OrganisedCrime:
    case DivisionKind::Forensics:
        return Branch::Investigation;
    case DivisionKind::ProfessionalStandards:
        return Branch::ProfessionalStandards;
    case DivisionKind::TrainingRecruitment:
        return Branch::Training;
    default:
        return Branch::Patrol;
    }
}

void Establishment::branchChanged(Id person) {
    if (person >= sizeOf(e.members) || member(person).division == kNo) return;
    const DivisionKind k = at(e.divisions, member(person).division).kind;
    if (!general(k) && branchOf(k) != at(w.people, person).branch) leave(person); // rosterDay finds a new place
}

double crewReadiness(const Simulation& sim, Id unit) {
    const State& e = sim.w.establishment;
    const auto& crew = at(sim.w.units, unit).crew;
    if (e.schema == 0) return 1;
    if (crew.empty()) return 0;
    double kit = 0;
    for (Id p : crew) kit += at(e.members, p).kit;
    return clamp01(kit / static_cast<double>(crew.size()));
}

double Establishment::crewFactor(const Incident& inc, const Unit& u) {
    if (e.schema == 0 || u.crew.empty()) return 1;
    const std::string& type = at(w.scenario.incidentTypes, inc.type).key;
    double skill = 0;
    for (Id p : u.crew) {
        const Member& m = member(p);
        if (m.division != kNo) skill = std::max(skill, relevance(at(e.divisions, m.division).kind, type) * m.qualification);
    }
    // Specialist support: the best prepared relevant division of this agency, or of a cooperating one at a discount.
    double demand = 0, support = 0;
    for (int k = 1; k < kDivisionKinds; ++k) demand = std::max(demand, relevance(static_cast<DivisionKind>(k), type));
    const Agency& ag = at(w.agencies, u.agency);
    if (demand > 0)
        for (const auto& d : e.divisions) {
            if (d.status != DivisionStatus::Active || general(d.kind)) continue;
            const double r = relevance(d.kind, type);
            if (r <= 0) continue;
            const double link = d.agency == u.agency ? 1 : std::max(0.0, at(ag.cooperation, d.agency) - 0.3);
            support = std::max(support, r * d.readiness * link);
        }
    const double stable = at(e.agencies, u.agency).stability;
    return (0.78 + 0.32 * u.kit) * (1 - 0.14 * demand + 0.38 * support) * (1 + 0.12 * skill) * (0.93 + 0.1 * stable);
}

void Establishment::incidentClosed(const Incident& inc, bool good) {
    if (e.schema == 0) return;
    const IncidentTypeDef& t = at(w.scenario.incidentTypes, inc.type);
    if (t.administrative) return;
    Agency& lead = at(w.agencies, inc.lead);
    Institution& i = institution(lead);
    const double late = inc.arrived ? clamp01(static_cast<double>(inc.arrived - inc.reported) / 3600.0) : 1;
    i.casualties += inc.casualties * (good ? 0.15 + late : 1.5);
    for (int k = 0; k < kinds(); ++k) {
        const double r = relevance(static_cast<DivisionKind>(k), t.key);
        if (r > 0) at(i.demand, k) += r * (0.4 + inc.severity) * (good ? 1 : 1.5);
    }
    for (Id d : divisionsOf(lead.id)) {
        Division& x = at(e.divisions, d);
        if (x.status != DivisionStatus::Active || relevance(x.kind, t.key) < 0.5) continue;
        ++x.calls;
        ++(good ? x.successes : x.failures);
        for (Id p : x.members)
            member(p).qualification = clamp01(member(p).qualification + 0.0004 * (1 - member(p).qualification));
        if (inc.severity > 0.65)
            note(x, std::string(good ? "supported a serious " : "could not prevent the loss of a serious ") + t.label);
    }
    if (!good && !t.lawful && inc.severity > 0.3) {
        // Complaints about the same agency and district are looked into together.
        const std::string& where = at(w.districts, inc.district).name;
        for (size_t k = e.cases.size(); k-- > 0 && w.now - e.cases[k].opened < 120 * kDay;) {
            Case& c = e.cases[k];
            if (c.kind != "service_failure" || c.agency != lead.id || c.stage == CaseStage::Closed ||
                !c.text.ends_with(where + "."))
                continue;
            ++c.similar;
            c.severity = clamp01(c.severity + 0.01);
            return;
        }
        openCase("service_failure", lead.id, kNo, 0.2 + 0.5 * inc.severity, 0.6,
                 "Residents complain that nobody dealt with a " + t.label + " in " + where + ".");
    }
}

void Establishment::day() {
    if (e.schema == 0) return;
    rosterDay();
    divisionsDay();
    ordersDay();
    for (auto& ag : w.agencies)
        if (today() % 7 == ag.id % 7) {
            wear(ag);
            procure(ag);
            distribute(ag);
        }
    concernsDay();
    casesDay();
    searchesDay();
    if (today() % kDaysPerYear == 0)
        for (auto& ag : w.agencies) annualReview(ag, false);
}

} // namespace metro::est
