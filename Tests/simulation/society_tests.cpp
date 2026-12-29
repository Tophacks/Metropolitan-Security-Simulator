// SPDX-License-Identifier: Apache-2.0
// Residents as characters in Town12: offences that somebody commits and perhaps nobody notices, police contact, custody,
// casualties and assemblies. Everything is watched second by second, as a camera would see it: nobody may appear out of nowhere.
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "Physics/Crowd.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <thread>

using namespace metro;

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
    CHECK(sim.w.society.enabled && sim.w.society.people.size() == sim.w.civilians.size());
    return sim;
}
const std::string& typeOf(const World& w, Id incident) {
    return at(w.scenario.incidentTypes, at(w.incidents, incident).type).key;
}

/// People who walk towards each other pass without walking through each other, and the order of the list does not matter.
void crowd() {
    for (const int count : {2, 28, 120}) {
        std::vector<physics::Walker> a;
        const double ring = std::max(6.0, count * 0.25);
        for (int i = 0; i < count; ++i) {
            const double t = 6.283185307179586 * i / count;
            physics::Walker k;
            k.x = ring * std::cos(t), k.y = ring * std::sin(t);
            a.push_back(k);
        }
        const std::vector<physics::Walker> first = a;
        double closest = 1e9;
        for (int step = 0; step < 1200; ++step) {
            for (size_t i = 0; i < a.size(); ++i) {
                const double dx = -first[i].x - a[i].x, dy = -first[i].y - a[i].y, away = std::hypot(dx, dy);
                const double v = std::min(1.3, away);
                a[i].wantX = away > 0.01 ? dx / away * v : 0, a[i].wantY = away > 0.01 ? dy / away * v : 0;
            }
            std::vector<physics::Walker> b(a.rbegin(), a.rend());
            physics::stepCrowd(a, 0.25);
            if (step % 97 == 0) {
                physics::stepCrowd(b, 0.25);
                std::reverse(b.begin(), b.end());
                for (size_t i = 0; i < a.size(); ++i) CHECK(std::hypot(a[i].x - b[i].x, a[i].y - b[i].y) < 1e-6);
            }
            for (size_t i = 0; i < a.size(); ++i)
                for (size_t k = 0; k < i; ++k) closest = std::min(closest, std::hypot(a[i].x - a[k].x, a[i].y - a[k].y));
        }
        int there = 0;
        for (size_t i = 0; i < a.size(); ++i) there += std::hypot(a[i].x + first[i].x, a[i].y + first[i].y) < 1.5;
        std::printf("  %d people: closest %.2f m between centres, %d arrived\n", count, closest, there);
        CHECK(closest > (count > 28 ? 0.2 : 0.4) && there >= count * 9 / 10);
    }
}

/// Offences are committed by somebody who went there. The police know only what they were told, and no view shows the rest.
void crime() {
    Simulation s = city(1);
    const World& w = s.w;
    std::set<Id> acting;
    for (int k = 0; k < 14 * 1440 * 2; ++k) {
        s.advance(30);
        for (const auto& o : w.society.offences) {
            if (o.stage != OffenceStage::Acting || !acting.insert(o.id).second || o.kind == OffenceKind::FalseReport) continue;
            double x, y, h;
            s.bodyPosition(at(w.civilians, o.offender).body, x, y, h);
            CHECK(std::hypot(x - o.place.x, y - o.place.y) < 1); // the offender is there in person
        }
    }
    int known = 0, unknown = 0, late = 0;
    std::set<Id> called;
    std::map<OffenceKind, int> kinds;
    for (const auto& o : w.society.offences) {
        if (o.stage != OffenceStage::Done) continue;
        ++kinds[o.kind];
        ++(o.incident == kNone ? unknown : known);
        if (o.incident == kNone) continue;
        const Incident& inc = at(w.incidents, o.incident);
        if (o.contact != kNone) { // in front of officers, who were there because of a call about something else
            const PoliceContact& k = at(w.society.contacts, o.contact);
            CHECK(k.civilian == o.offender && k.incident == o.incident && o.t >= k.started && inc.reported <= o.t);
            called.insert(o.incident);
            continue;
        }
        CHECK(inc.created >= o.t && inc.reported > o.t);
        late += inc.reported - o.t > kHour;
        called.insert(o.incident);
    }
    std::printf("  %d offences the police know of, %d of them an hour or more later, and %d they do not\n", known, late, unknown);
    CHECK(known > 30 && unknown > 20 && late > 10 && kinds.size() >= 8);
    for (const auto& i : w.incidents) { // no such incident without a person who caused it
        const std::string& key = typeOf(w, i.id);
        if (key == "property_crime" || key == "violent_crime" || key == "public_disturbance" || key == "financial_crime")
            CHECK(called.count(i.id));
    }
    int charged = 0, innocent = 0;
    for (const auto& f : w.society.cases) {
        CHECK(called.count(f.incident));
        for (const auto& c : f.clues) CHECK(c.points != kNone && c.t >= at(w.incidents, f.incident).reported - kHour);
        charged += f.stage == CaseStage::Charged;
        const Offence* o = nullptr;
        for (const auto& k : w.society.offences)
            if (k.incident == f.incident) o = &k;
        for (const auto& c : f.clues) innocent += c.points != o->offender;
    }
    std::printf("  %d cases, %d charged, %d clues that point to the wrong person\n", sizeOf(w.society.cases), charged, innocent);
    CHECK(charged > 3 && innocent > 0 && charged < known);
    CHECK(!w.society.assessments.empty());
    const std::string view = stateJson(s); // what the minister is shown
    CHECK(view.find("\"public_safety\":{\"reported\":" + std::to_string(w.society.stats.reported) + ",") != std::string::npos);
    CHECK(w.society.stats.reported < w.society.stats.committed);
    for (const char* secret : {"\"committed\"", "\"offender\"", "\"network\"", "\"witnessed\"", "\"suspect\""})
        CHECK(view.find(secret) == std::string::npos);
}

struct Seen {
    double x = 0, y = 0;
    SimTime t = 0;
};

/// Officers walk up to people, talk, sometimes run after them, and drive them to a station; medics treat people where they lie
/// and drive them to hospital. Nobody jumps from one place to another on the way.
void contact() {
    Simulation s = city(3);
    const World& w = s.w;
    std::map<Id, Seen> officers, civilians;
    std::map<Id, std::set<ContactStage>> stages;
    std::map<Id, std::set<CareStage>> care;
    double fastest = 0;
    int samples = 0;
    const auto follow = [&](std::map<Id, Seen>& seen, Id id, const Body& b) {
        double x, y, h;
        s.bodyPosition(b, x, y, h);
        if (const auto k = seen.find(id); k != seen.end() && w.now - k->second.t == 1) {
            const double v = std::hypot(x - k->second.x, y - k->second.y);
            fastest = std::max(fastest, v), ++samples;
            CHECK(v < 8);
        }
        seen[id] = {x, y, w.now};
    };
    size_t oldContacts = 0, oldPatients = 0;
    for (SimTime end = 8 * kDay; w.now < end;) {
        s.advance(1);
        const auto& contacts = w.society.contacts;
        while (oldContacts < contacts.size() && contacts[oldContacts].stage == ContactStage::Over) ++oldContacts;
        for (size_t i = oldContacts; i < contacts.size(); ++i) {
            const PoliceContact& k = contacts[i];
            stages[k.id].insert(k.stage);
            const Civilian& c = at(w.civilians, k.civilian);
            if (k.stage == ContactStage::Transport) {
                CHECK(c.state == CivilianState::Custody && c.body.at.is(PlaceKind::Vehicle, at(w.units, k.unit).vehicle));
                CHECK(at(w.units, k.unit).status == UnitStatus::Transporting);
            } else if (k.stage != ContactStage::Over) {
                follow(civilians, k.civilian, c.body);
                if (k.stage != ContactStage::Approach) follow(officers, k.officer, at(w.people, k.officer).body);
            }
        }
        const auto& patients = w.society.patients;
        while (oldPatients < patients.size() && patients[oldPatients].stage == CareStage::Over) ++oldPatients;
        for (size_t i = oldPatients; i < patients.size(); ++i) {
            const Patient& p = patients[i];
            care[p.id].insert(p.stage);
            const Civilian& c = at(w.civilians, p.civilian);
            if (p.stage == CareStage::Over) continue;
            CHECK(c.state == CivilianState::AwaitingCare);
            if (p.stage == CareStage::Riding) {
                const Vehicle& v = at(w.vehicles, at(w.units, p.unit).vehicle);
                CHECK(c.body.at.is(PlaceKind::Vehicle, v.id) && provides(v.kind, Capability::Medical));
            } else {
                follow(civilians, p.civilian, c.body);
                if (p.stage >= CareStage::Treating) follow(officers, p.medic, at(w.people, p.medic).body);
            }
        }
    }
    int arrests = 0, ridden = 0, treated = 0;
    for (const auto& k : w.society.contacts) {
        const auto& seen = stages[k.id];
        if (k.purpose == Purpose::Interview && k.outcome == "heard as a witness") CHECK(seen.count(ContactStage::Talk));
        if (!seen.count(ContactStage::Transport)) continue;
        ++arrests;
        CHECK(seen.count(ContactStage::Approach) && seen.count(ContactStage::Restrain) && seen.count(ContactStage::Escort));
        CHECK(k.offence != kNone || k.file != kNone); // nobody is detained without a reason on file
    }
    for (const auto& p : w.society.patients) {
        ridden += care[p.id].count(CareStage::Riding);
        treated += care[p.id].count(CareStage::Treating);
        if (p.stage == CareStage::Over && p.outcome == "admitted to hospital" && care[p.id].count(CareStage::Riding))
            CHECK(p.reached > p.t);
    }
    int held = 0;
    for (const auto& h : w.society.custody) held += h.stage != CustodyStage::Over;
    std::printf("  %d arrests, %d treated, %d taken to hospital by ambulance, %d in custody; fastest anybody moved %.1f m/s in "
                "%d samples\n",
                arrests, treated, ridden, held, fastest, samples);
    CHECK(arrests >= 3 && treated > 30 && ridden > 10);
    CHECK(sizeOf(w.society.custody) == w.society.stats.arrests || sizeOf(w.society.custody) + 1 == w.society.stats.arrests);
}

/// Assemblies are peaceful unless some of those present choose otherwise, and nobody is detained for having been there.
void assembly() {
    int peaceful = 0, disorderly = 0, marches = 0, total = 0, unlawful = 0, there = 0;
    for (const uint64_t seed : {3, 4}) {
        Simulation s = city(seed);
        const World& w = s.w;
        std::map<Id, Seen> people;
        double marched = 0;
        for (SimTime end = 16 * kDay; w.now < end;) {
            bool active = false, moving = false;
            for (const auto& a : w.society.assemblies)
                active |= a.phase != AssemblyPhase::Over, moving |= a.phase == AssemblyPhase::March;
            s.advance(moving ? 1 : active ? 30 : 600);
            for (const auto& a : w.society.assemblies) {
                if (a.phase != AssemblyPhase::March) continue;
                marched = std::max(marched, a.head);
                for (const auto& m : a.members) {
                    if (m.presence != Presence::Here) continue;
                    double x, y, h;
                    s.bodyPosition(at(w.civilians, m.civilian).body, x, y, h);
                    if (const auto k = people.find(m.civilian); k != people.end() && w.now - k->second.t == 1)
                        CHECK(std::hypot(x - k->second.x, y - k->second.y) < 4); // walking, and at most pushed aside
                    people[m.civilian] = {x, y, w.now};
                }
            }
        }
        for (const auto& a : w.society.assemblies) {
            if (a.phase != AssemblyPhase::Over) continue;
            ++total, ++(a.disorder ? disorderly : peaceful);
            marches += a.head > 100;
            there += a.peak;
            for (const auto& m : a.members) unlawful += m.unlawful > 0;
            CHECK(a.closed == kNone && at(w.incidents, a.incident).status == IncidentStatus::Resolved);
            for (const auto& i : w.incidents)
                if (i.parent == a.incident && typeOf(w, i.id) == "civil_disturbance") CHECK(a.disorder);
            for (const auto& k : w.society.contacts) {
                if (k.purpose != Purpose::Arrest || k.offence == kNone || at(w.society.offences, k.offence).assembly != a.id)
                    continue;
                const auto m =
                    std::find_if(a.members.begin(), a.members.end(), [&](const Attendee& x) { return x.civilian == k.civilian; });
                CHECK(m != a.members.end() && m->unlawful > 0); // only for what this person did
            }
        }
        for (const auto& i : w.incidents)
            if (typeOf(w, i.id) == "civil_disturbance") CHECK(i.parent != kNone);
        if (marches) CHECK(marched > 100);
    }
    std::printf("  %d assemblies, %d of them marches, %d attendances; %d with disorder, %d people broke the law\n", total,
                marches, there, disorderly, unlawful);
    CHECK(total >= 8 && marches >= 1 && peaceful > disorderly && disorderly >= 1);
    CHECK(unlawful * 20 < there);
}

/// How many crews go to a call is the judgement of its leader, not a property of the call.
void judgement() {
    double crews[2] = {}, minutes[2] = {};
    int calls[2] = {}, expired[2] = {};
    for (const int careful : {0, 1}) {
        Simulation s = city(5);
        for (auto& ag : s.w.agencies)
            ag.effective[idx(Policy::Preparedness)] = ag.directive[idx(Policy::Preparedness)] = careful ? 1.0 : 0.0;
        const World& w = s.w;
        std::set<Id> seen;
        std::map<std::pair<Id, int>, std::set<size_t>> sent;
        for (SimTime end = 10 * kDay; w.now < end;) {
            s.advance(30);
            for (Id id : w.activeIncidents) {
                const Incident& i = at(w.incidents, id);
                if (i.status != IncidentStatus::Reported || i.units.empty() || !seen.insert(id).second) continue;
                crews[careful] += static_cast<double>(i.units.size()), ++calls[careful];
                sent[{i.reportedType, static_cast<int>(i.reportedSeverity * 5)}].insert(i.units.size());
            }
        }
        int varied = 0;
        for (const auto& [call, counts] : sent) varied += counts.size() > 1;
        CHECK(varied >= 5); // calls that look alike do not all get the same answer
        int reached = 0;
        for (const auto& i : w.incidents) {
            expired[careful] += i.status == IncidentStatus::Expired;
            if (i.arrived) minutes[careful] += static_cast<double>(i.arrived - i.reported) / 60, ++reached;
        }
        minutes[careful] /= std::max(1, reached);
    }
    std::printf("  crews first sent to a call: %.2f by careful agencies, %.2f by others; %.1f and %.1f min; %d and %d expired\n",
                crews[1] / calls[1], crews[0] / calls[0], minutes[1], minutes[0], expired[1], expired[0]);
    CHECK(crews[1] / calls[1] > crews[0] / calls[0] + 0.1);
    CHECK(minutes[0] < 20 && minutes[1] < 20 && expired[0] < calls[0] / 20 && expired[1] < calls[1] / 20);
}

/// A save made in the middle of an arrest, an ambulance ride or a march goes on exactly as the original does.
void saves() {
    Simulation s = city(4);
    const World& w = s.w;
    std::set<std::string> done;
    for (SimTime end = 40 * kDay; w.now < end && done.size() < 3;) {
        s.advance(20);
        std::string what;
        for (const auto& k : w.society.contacts)
            if (k.stage == ContactStage::Escort || k.stage == ContactStage::Transport) what = "arrest";
        for (const auto& p : w.society.patients)
            if (p.stage == CareStage::Riding && !done.count("ambulance")) what = "ambulance";
        for (const auto& a : w.society.assemblies)
            if (a.phase == AssemblyPhase::March && !done.count("march")) what = "march";
        if (what.empty() || !done.insert(what).second) continue;
        Simulation t;
        const std::string text = s.save();
        CHECK(t.load(text).empty());
        CHECK(t.save() == text);
        for (int k = 0; k < 9; ++k) t.advance(20 * kMinute);
        s.advance(3 * kHour);
        CHECK(t.stateHash() == s.stateHash());
        std::printf("  saved during: %s\n", what.c_str());
    }
    CHECK(done.size() == 3);
}

/// Everybody is in one place at a time, all the time.
void sanity() {
    Simulation s = city(2);
    const World& w = s.w;
    for (int k = 0; k < 21 * 144; ++k) {
        s.advance(10 * kMinute);
        std::vector<int> inside(w.buildings.size());
        for (const auto& c : w.civilians) {
            const Character& p = at(w.society.people, c.id);
            CHECK((c.mover != kNone) == (c.state == CivilianState::Travelling));
            if (c.state == CivilianState::Home || c.state == CivilianState::Working) CHECK(c.body.at.kind == PlaceKind::Building);
            if (c.state == CivilianState::Deceased) CHECK(c.body.at.kind == PlaceKind::None);
            if (c.body.car != kNone && p.errand != Errand::Flee) CHECK(at(w.vehicles, c.body.car).owner == c.id);
            if (c.inside != kNone) ++at(inside, c.inside);
        }
        for (const auto& b : w.buildings) CHECK(b.occupants == at(inside, b.id));
        for (const auto& u : w.units) CHECK(u.status != UnitStatus::Transporting || u.mover != kNone);
    }
    int ready = 0;
    for (const auto& v : w.vehicles)
        ready += v.kind == VehicleKind::Ambulance && (v.status == VehicleStatus::Available || v.status == VehicleStatus::InUse);
    CHECK(ready >= 4); // the service keeps going
    CHECK(w.society.stats.meetings > 1000);
}

/// What a single officer perceives and chooses. Nothing here knows the truth except the eyes, and those can be mistaken.
void threat_() {
    using namespace threat;
    Rng r{77};
    const auto watch = [&](Impression& v, const Observer& o, const Sight& s, int seconds) {
        for (int i = 0; i < seconds; ++i) look(v, o, s, r);
    };
    const Observer steady{0.7, 0.8, 0.8, 0.15, 0.1, 0.7, 0.6, 0.4, 0.6}, tense{0.5, 0.3, 0.3, 0.85, 0.5, 0.3, 0.3, 0, 0.2};
    int hidden = 0, open = 0, wrong = 0, corrected = 0, calmed = 0, forceAfter = 0, lost = 0;
    constexpr int kRuns = 400;
    for (int n = 0; n < kRuns; ++n) {
        const Observer& o = n % 2 ? steady : tense;
        Impression a, b, c;
        watch(a, o, {false, 12, 1, Carries::Weapon, true, Stance::Menacing}, 30); // behind a corner
        hidden += a.armed > 0.3 || a.danger > 0.2;
        watch(b, o, {true, 12, 1, Carries::Weapon, true, Stance::Menacing}, 30);
        open += b.armed > 0.7 && b.danger > 0.5;
        // It is over when the person gives up, and the officer notices.
        watch(b, o, {true, 12, 1, Carries::Weapon, false, Stance::Yielding}, 8);
        calmed += b.yields && b.danger < 0.2;
        Setting near;
        near.means = true, near.bystanders = 3;
        forceAfter += weigh(b, o, near, r).response == Response::Defend;
        // After a call that spoke of a weapon: an ordinary thing in the hand, first far away at night, then close in daylight.
        c.armed = 0.35;
        watch(c, o, {true, 40, 0.55, Carries::Harmless, true, Stance::Uneasy}, 12);
        const bool mistaken = c.armed > 0.5;
        wrong += mistaken;
        watch(c, o, {true, 7, 1, Carries::Harmless, true, Stance::Uneasy}, 20);
        corrected += mistaken && c.armed < 0.3;
        // The danger is out of sight: it fades, and nobody uses force against what they cannot see.
        Impression d;
        d.armed = 0.95, d.danger = 0.95, d.doubt = 0.1;
        watch(d, o, {false, 12, 1, Carries::Weapon, true, Stance::Attacking}, 40);
        lost += d.danger < 0.4 && d.doubt > 0.8 && weigh(d, o, near, r).response != Response::Defend;
    }
    std::printf(
        "  hidden weapon noticed %d, visible one %d, surrender seen %d of %d; %d mistaken at a distance, %d of them corrected\n",
        hidden, open, calmed, kRuns, wrong, corrected);
    CHECK(hidden == 0 && open > kRuns * 0.85 && calmed > kRuns * 0.95 && forceAfter == 0 && lost == kRuns);
    CHECK(wrong > kRuns / 40 && wrong < kRuns / 2 && corrected > wrong * 0.8);

    // The same situation, different people. A weapon alone is never answered with force.
    std::array<int, kResponseCount> calmAnswers{}, tenseAnswers{}, attacked{};
    for (int n = 0; n < kRuns; ++n) {
        Impression held;
        held.sees = held.seen = true, held.armed = 0.95, held.danger = 0.42, held.doubt = 0.2;
        Setting s;
        s.means = true, s.asked = true, s.colleagues = 1, s.bystanders = 2;
        ++calmAnswers[idx(weigh(held, steady, s, r).response)];
        ++tenseAnswers[idx(weigh(held, tense, s, r).response)];
        held.danger = 0.95;
        ++attacked[idx(weigh(held, n % 2 ? steady : tense, s, r).response)];
    }
    const auto count = [](const auto& a, Response k) { return a[idx(k)]; };
    std::printf(
        "  weapon held: steady officers negotiate %d, take shelter %d; tense ones %d and %d; attacked: force %d, shelter %d\n",
        count(calmAnswers, Response::Talk), count(calmAnswers, Response::Shelter), count(tenseAnswers, Response::Talk),
        count(tenseAnswers, Response::Shelter), count(attacked, Response::Defend), count(attacked, Response::Shelter));
    CHECK(count(calmAnswers, Response::Defend) == 0 && count(tenseAnswers, Response::Defend) == 0);
    CHECK(count(calmAnswers, Response::Talk) > kRuns / 2 && count(tenseAnswers, Response::Shelter) > kRuns / 2);
    CHECK(count(attacked, Response::Defend) > 0 && count(attacked, Response::Shelter) > 0);

    // A colleague's word changes a view, and more so from somebody who is trusted.
    Impression knows, much, little;
    knows.sees = true, knows.armed = 0.95, knows.doubt = 0.1, knows.danger = 0.7;
    hear(much, knows, 0.9), hear(little, knows, 0.2);
    CHECK(much.armed > little.armed && little.armed > 0.05 && much.armed < knows.armed);
}

/// Officers meet people who may be dangerous, in a town with short tempers.
void standoff() {
    std::map<std::string, int> outcomes;
    std::set<Response> responses, chosen[2];
    int teams = 0, changed = 0, yielded = 0, armed = 0, mistaken = 0, hurt = 0, reviewed = 0, walls = 0, recorded = 0, saved = 0;
    double fastest = 0;
    for (const uint64_t seed : {1, 2, 3}) {
        Simulation s = city(seed);
        for (auto& p : s.w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4;
        const World& w = s.w;
        std::map<Id, Seen> officers;
        std::map<std::pair<Id, Id>, std::set<Response>> each;
        size_t old = 0;
        for (SimTime end = 12 * kDay; w.now < end;) {
            bool busy = false;
            const auto& contacts = w.society.contacts;
            while (old < contacts.size() && contacts[old].stage == ContactStage::Over) ++old;
            for (size_t i = old; i < contacts.size(); ++i)
                busy |= contacts[i].stage != ContactStage::Over && contacts[i].standoff;
            s.advance(busy ? 1 : 60);
            for (size_t i = old; i < contacts.size(); ++i) {
                const PoliceContact& k = contacts[i];
                if (k.stage != ContactStage::Standoff) continue;
                for (const auto& v : k.views) {
                    each[{k.id, v.officer}].insert(v.response);
                    responses.insert(v.response);
                    double x, y, h;
                    s.bodyPosition(at(w.people, v.officer).body, x, y, h);
                    if (const auto p = officers.find(v.officer); p != officers.end() && w.now - p->second.t == 1)
                        fastest = std::max(fastest, std::hypot(x - p->second.x, y - p->second.y));
                    officers[v.officer] = {x, y, w.now};
                    if (v.sees) { // only what is in plain view
                        double a, b;
                        s.bodyPosition(at(w.civilians, k.civilian).body, a, b, h);
                        CHECK(std::hypot(x - a, y - b) < 90);
                    }
                    hurt += v.hurt;
                }
                teams += !k.helpers.empty();
                if (saved < 2 && k.views.size() > 1 && (w.now - k.since) == 9) { // a save in the middle of it
                    ++saved;
                    Simulation t;
                    CHECK(t.load(s.save()).empty());
                    Simulation u;
                    CHECK(u.load(s.save()).empty());
                    for (int n = 0; n < 1800; ++n) t.advance(1);
                    u.advance(1800);
                    CHECK(t.stateHash() == u.stateHash());
                }
            }
        }
        for (const auto& [who, answers] : each) changed += answers.size() > 1;
        for (const auto& k : w.society.contacts)
            if (k.standoff && k.stage == ContactStage::Over) ++outcomes[k.outcome], armed += k.force == 2;
        for (const auto& d : w.society.decisions) {
            ++recorded;
            if (d.response == Response::Defend) {
                CHECK(d.review && d.danger > 0.82 && d.armed > 0.5); // an immediate danger was perceived
            }
            reviewed += !d.finding.empty();
        }
        yielded += w.society.stats.yielded, mistaken += w.society.stats.mistaken;
        // Lines of sight: through the middle of a building there is none.
        for (Id b = 0; b < sizeOf(w.buildings); b += 7) {
            const Building& x = at(w.buildings, b);
            const double far = x.width + x.depth;
            walls += !s.inSight(x.x - far, x.y, x.x + far, x.y);
            CHECK(!s.inSight(x.x - far, x.y - 0.1, x.x + far, x.y + 0.1));
        }
        const std::string view = stateJson(s); // the minister learns of decisions, not of the truth behind them
        CHECK(view.find("\"decisions\":[") != std::string::npos && view.find("\"carries\"") == std::string::npos);
    }
    for (const auto& [what, n] : outcomes) std::printf("  %s: %d\n", what.c_str(), n);
    std::printf(
        "  %d gave up, %d misread, force against %d, %d decisions on record, %d reviewed, %d officers changed their mind; "
        "fastest %.1f m/s\n",
        yielded, mistaken, armed, recorded, reviewed, changed, fastest);
    CHECK(yielded > 5 && mistaken > 0 && yielded > armed && teams > 0 && changed > 20 && saved == 2 && walls > 0);
    CHECK(responses.size() >= 6 && outcomes.size() >= 3 && fastest < 8);
}

/// A building on fire is left, by most people quickly, and nobody is still waiting in the street once it is over.
void alarm() {
    Simulation s = city(5);
    World& w = s.w;
    s.advance(kDay + 3 * kHour); // at night most people are at home
    Id type = kNone, building = kNone;
    for (Id t = 0; t < sizeOf(w.scenario.incidentTypes); ++t)
        if (at(w.scenario.incidentTypes, t).key == "fire") type = t;
    std::vector<int> inside(w.buildings.size());
    for (const auto& c : w.civilians)
        if (c.inside != kNone) ++inside[static_cast<size_t>(c.inside)];
    building = static_cast<Id>(std::max_element(inside.begin(), inside.end()) - inside.begin());
    const int before = inside[static_cast<size_t>(building)];
    std::set<Id> were;
    for (const auto& c : w.civilians)
        if (c.inside == building) were.insert(c.id);
    const Id fire = s.createIncident(type, at(w.buildings, building).district, 0.7, kNone, kNone, building);
    const Id id = sizeOf(w.society.evacuations) - 1;
    CHECK(at(w.society.evacuations, id).incident == fire && before > 5);
    const auto still = [&] {
        int n = 0;
        for (Id c : were) n += at(w.civilians, c).inside == building;
        return n;
    };
    int early = 0;
    size_t outside = 0;
    std::string half;
    for (int i = 0; i < 90; ++i) {
        s.advance(10);
        if (i == 8) early = still(), half = s.save();
        size_t n = 0;
        for (Id c : were) n += w.society.people[static_cast<size_t>(c)].errand == Errand::Evacuate;
        outside = std::max(outside, n);
    }
    const bool burning = !at(w.society.evacuations, id).over;
    std::printf("  %d inside, %d still there after 90 s, %d after 15 minutes, %zu in the street, %d overcome\n", before, early,
                still(), outside, at(w.society.evacuations, id).overcome);
    CHECK(early > 0); // not everybody at the same moment
    CHECK(burning && still() == 0 && outside * 2 > were.size());
    CHECK(stateJson(s).find("\"evacuated\"") != std::string::npos);
    Simulation t = city(5);
    CHECK(t.load(half).empty());
    t.advance(w.now - t.w.now);
    CHECK(t.save() == s.save());
    s.advance(2 * kDay);
    CHECK(at(w.society.evacuations, id).over);
    for (const auto& p : w.society.people) CHECK(p.errand != Errand::Evacuate || !at(w.society.evacuations, p.task).over);
}

/// Ordinary police work in the street, second by second: somebody waits for the crew and is heard, nobody stands about without a
/// task, nobody jumps from place to place and nobody stands in a parked car.
void scene() {
    Simulation s = city(7);
    World& w = s.w;
    s.advance(7 * kHour);
    std::map<Id, std::array<double, 2>> last;
    std::map<Id, SimTime> since;
    std::set<std::string> seen;
    std::set<Id> attended;
    int on = 0, idle = 0, jumps = 0, inside = 0, talking = 0, faraway = 0;
    std::string half;
    EntityBudget all;
    all.radius = 1e9, all.maxPeople = all.maxVehicles = 1 << 20;
    for (int i = 0; i < 9 * kHour; ++i) {
        s.advance(1);
        if (half.empty() && std::any_of(w.society.beats.begin(), w.society.beats.end(), [](const Beat& b) { return b.step > 3; }))
            half = s.save();
        std::map<Id, std::array<double, 2>> now;
        for (const auto& u : w.units) {
            if (u.status == UnitStatus::OnScene) attended.insert(u.incident);
            if (u.vehicle == kNone || (u.status != UnitStatus::OnScene && u.status != UnitStatus::Patrolling)) continue;
            for (Id p : u.crew) {
                const Place& a = at(w.people, p).body.at;
                if (a.kind != PlaceKind::Point) continue;
                now[p] = {a.x, a.y};
                ++on;
                const bool contact = s.engaged(u.id);
                const auto beat =
                    std::find_if(w.society.beats.begin(), w.society.beats.end(), [&](const Beat& b) { return b.person == p; });
                idle += beat == w.society.beats.end() && !contact;
                talking += contact;
                double x, y, h;
                s.vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
                faraway += std::hypot(a.x - x, a.y - y) > 200;
                if (const auto q = last.find(p); q != last.end()) {
                    const double step = std::hypot(a.x - q->second[0], a.y - q->second[1]);
                    jumps += step > 6.5;
                    if (step > 0.01) since[p] = w.now;
                }
                if (i % 20 == 0 && w.now - since[p] < 2) continue; // passing
                if (i % 20 == 0)
                    for (const auto& v : w.vehicles) {
                        if (v.mover != kNone || (v.place.kind != PlaceKind::Space && v.place.kind != PlaceKind::Point)) continue;
                        double vx, vy, vh;
                        s.vehiclePosition(v, vx, vy, vh);
                        const double dx = a.x - vx, dy = a.y - vy;
                        inside += std::abs(dx * std::cos(vh) + dy * std::sin(vh)) < 2 &&
                                  std::abs(dy * std::cos(vh) - dx * std::sin(vh)) < 0.7;
                    }
            }
        }
        last = std::move(now);
        if (i % 60 == 0) {
            const std::string j = entitiesJson(s, 0, 0, all);
            for (const char* k : {"survey", "examine", "record", "radio", "direct", "talk"})
                if (j.find("\"doing\":\"" + std::string(k) + '"') != std::string::npos) seen.insert(k);
        }
    }
    const SocietyStats& t = w.society.stats;
    std::printf(
        "  %zu incidents attended, %d callers waited, %d accounts, %d chats; %d officer seconds on foot, %d without a task, "
        "%d with somebody, %d jumps, %d in a car, %d far away\n",
        attended.size(), t.callers, t.accounts, t.chats, on, idle, talking, jumps, inside, faraway);
    CHECK(attended.size() > 5 && on > 5000);
    CHECK(t.callers > 3 && t.accounts * 2 >= t.callers);
    CHECK(idle * 50 < on);
    CHECK(talking * 20 > static_cast<int>(attended.size()) * 60);
    CHECK(jumps == 0);
    CHECK(inside == 0);
    CHECK(faraway == 0);
    CHECK(seen.size() == 6);
    Simulation again = city(7);
    CHECK(!half.empty() && again.load(half).empty());
    again.advance(w.now - again.w.now);
    CHECK(again.save() == s.save());
    s.advance(2 * kDay);
    for (const auto& c : w.civilians) // nobody waits for ever
        if (const Character& p = w.society.people[static_cast<size_t>(c.id)]; p.errand == Errand::Report)
            CHECK(at(w.incidents, p.task).status == IncidentStatus::Reported ||
                  at(w.incidents, p.task).status == IncidentStatus::OnScene);
}

/// Contested acts: what happened, what people say about it and what an inquiry finds are three different things.
struct Town {
    int acts[5] = {}, found[5] = {}, inquiries = 0, closed = 0, blamedWrongly = 0, clearedWrongly = 0, conflicting = 0,
        complaints = 0;
    int cases = 0, unjust = 0, caught = 0;
    int unfounded = 0, reopened = 0, hidden = 0, sanctioned = 0;
    double trust = 0, cabinet = 0;
    void operator+=(const Town& o) {
        for (int i = 0; i < 5; ++i) acts[i] += o.acts[i], found[i] += o.found[i];
        inquiries += o.inquiries, closed += o.closed, conflicting += o.conflicting, complaints += o.complaints;
        blamedWrongly += o.blamedWrongly, clearedWrongly += o.clearedWrongly, cases += o.cases, unjust += o.unjust;
        caught += o.caught, unfounded += o.unfounded, reopened += o.reopened, hidden += o.hidden, sanctioned += o.sanctioned;
    }
};
Town years(uint64_t seed, double integrity, double culture, const char* name) {
    Simulation s = city(seed);
    for (auto& p : s.w.society.people) p.impulse = 0.5 + 0.5 * p.impulse; // more to do for everybody
    for (auto& p : s.w.people) p.integrity = clamp01(integrity + 0.2 * (p.integrity - 0.8));
    for (auto& a : s.w.agencies) a.culture = culture;
    const World& w = s.w;
    Town t;
    while (w.now < 56 * kDay) s.advance(kDay);
    for (const auto& q : w.society.inquiries) {
        ++t.inquiries, ++t.acts[idx(q.truth)];
        t.complaints += q.complaint, t.unfounded += q.complaint && q.truth == Nature::NoFault, t.reopened += q.reopened;
        CHECK(!q.accounts.empty() && q.accounts[0].source == Source::Officer);
        double low = 1, high = 0;
        for (const auto& a : q.accounts) low = std::min(low, a.claim), high = std::max(high, a.claim);
        t.conflicting += high - low > 0.4;
        if (!q.closed) continue;
        ++t.closed, ++t.found[idx(q.finding)];
        const bool wrong = q.truth != Nature::NoFault, blamed = q.finding != Nature::NoFault && q.finding != Nature::Unresolved;
        t.blamedWrongly += blamed && !wrong, t.clearedWrongly += wrong && q.finding == Nature::NoFault;
        t.sanctioned += q.sanction != Sanction::None;
        if (blamed) CHECK(q.conduct != kNone && at(w.conduct, q.conduct).known);
        if (wrong && q.finding == Nature::NoFault && q.conduct != kNone) t.hidden += !at(w.conduct, q.conduct).known;
    }
    for (const auto& c : w.civilians) t.trust += c.trust / static_cast<double>(w.civilians.size());
    t.cabinet = w.society.cabinet;
    const std::string view = stateJson(s);
    CHECK(view.find("\"inquiries\":[{") != std::string::npos);
    for (const char* secret : {"\"truth\"", "\"tr\"", "disproportionate", "force_excessive"})
        CHECK(view.find(secret) == std::string::npos);
    std::printf(
        "  %s: %d inquiries, %d complaints (%d without good reason), accounts conflict in %d\n    really: %d no fault, %d "
        "mistakes, "
        "%d negligence, %d deliberate; found: %d, %d, %d, %d, %d unresolved\n    %d blamed wrongly, %d cleared wrongly, %d "
        "reopened, %d sanctions; trust %.3f, government %.3f\n",
        name, t.inquiries, t.complaints, t.unfounded, t.conflicting, t.acts[0], t.acts[1], t.acts[2], t.acts[3], t.found[0],
        t.found[1], t.found[2], t.found[3], t.found[4], t.blamedWrongly, t.clearedWrongly, t.reopened, t.sanctioned, t.trust,
        t.cabinet);
    // How often inquiries are right, over many cases of each nature. What happened in a few weeks is too little to tell.
    const Id before = sizeOf(s.w.society.inquiries), cases = std::min<Id>(sizeOf(w.society.contacts), 400);
    for (const Nature truth : {Nature::NoFault, Nature::Deliberate})
        for (Id k = 0; k < cases; ++k) {
            const PoliceContact c = at(w.society.contacts, k);
            Inquiry q;
            q.officer = c.officer, q.civilian = c.civilian, q.incident = c.incident, q.contact = c.id;
            q.truth = truth, q.harm = 0.2, q.complaint = true;
            s.openInquiry(q, &c);
            Inquiry heard = s.w.society.inquiries.back();
            s.closeInquiry(heard);
            const bool blamed = heard.finding != Nature::NoFault && heard.finding != Nature::Unresolved;
            (truth == Nature::NoFault ? t.unjust : t.caught) += blamed;
        }
    t.cases = cases;
    CHECK(sizeOf(s.w.society.inquiries) == before + 2 * cases);
    std::printf("    of %d lawful acts %d are blamed, of %d deliberate wrongs %d\n", cases, t.unjust, cases, t.caught);
    return t;
}
void inquiry() {
    Town good, poor;
    Town more[2]; // two towns of each kind, for what is rare
    std::thread a([&] { poor = years(8, 0.3, 0.25, "corrupt services"); });
    std::thread b([&] { more[0] = years(9, 0.95, 0.9, "principled services, second town"); });
    std::thread c([&] { more[1] = years(9, 0.3, 0.25, "corrupt services, second town"); });
    good = years(8, 0.95, 0.9, "principled services");
    a.join(), b.join(), c.join();
    good += more[0], poor += more[1];
    // No quota: deliberate wrongs come from character, strain and culture. Mistakes happen to everybody.
    CHECK(poor.acts[3] > 2 * good.acts[3] + 5 && good.acts[3] * 10 < good.inquiries);
    CHECK(good.acts[1] > 0 && poor.acts[1] > 0 && good.acts[0] > 0);
    CHECK(good.unfounded > 0 && good.conflicting > 0 && poor.conflicting > 0);
    CHECK(poor.clearedWrongly > good.clearedWrongly && poor.hidden > 0); // silence protects
    CHECK(good.sanctioned + poor.sanctioned > 0);
    // Findings can be wrong both ways, and yet the truth counts for much. Silence protects the guilty.
    for (const Town* t : {&good, &poor}) {
        CHECK(t->cases >= 200 && t->unjust * 5 < t->cases);
        CHECK(t->caught < t->cases && t->caught > 3 * t->unjust);
    }
    CHECK(good.unjust + poor.unjust > 0);
    CHECK(good.caught * poor.cases > poor.caught * good.cases);
    CHECK(good.found[4] + poor.found[4] > 0);
}

/// Pausing, watching second by second and skipping days lead to the same town.
void pace() {
    Simulation a = city(6), b = city(6);
    for (int k = 0; k < 9; ++k) a.advance(kDay);
    Rng r{5};
    while (b.w.now < 9 * kDay) b.advance(std::min<SimTime>(9 * kDay - b.w.now, 1 + r.index(400)));
    CHECK(a.stateHash() == b.stateHash() && a.w.society.stats.contacts > 20);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{
        {"crowd", crowd},     {"crime", crime},   {"contact", contact}, {"assembly", assembly}, {"judgement", judgement},
        {"saves", saves},     {"sanity", sanity}, {"threat", threat_},  {"standoff", standoff}, {"pace", pace},
        {"inquiry", inquiry}, {"alarm", alarm},   {"scene", scene}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks.load(), failures.load());
    return failures ? 1 : 0;
}
