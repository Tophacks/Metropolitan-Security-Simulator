// SPDX-License-Identifier: Apache-2.0
// Residents as characters in Town12: offences that somebody commits and perhaps nobody notices, police contact, custody,
// casualties and assemblies. Everything is watched second by second, as a camera would see it: nobody may appear out of nowhere.
#include "Events/BattleGround.h"
#include "Events/Forces.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "Physics/Crowd.h"
#include "World/Interior.h"
#include "World/Replay.h"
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
#include <mutex>
#include <set>
#include <thread>
#include <utility>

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
Simulation city(uint64_t seed, Profile profile = Profile::Realism) {
    Scenario s;
    CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
    CHECK(attachMap(slurp("maps/town12.json"), s).empty());
    s.tuning.profile = profile;
    Simulation sim;
    CHECK(sim.create(s, seed).empty());
    CHECK(sim.w.society.enabled && sim.w.society.people.size() == sim.w.civilians.size());
    return sim;
}
const std::string& typeOf(const World& w, Id incident) {
    return at(w.scenario.incidentTypes, at(w.incidents, incident).type).key;
}

/// Nobody stands inside a house or in the same spot as somebody else while the police deal with something.
void apart() {
    long seconds = 0, people = 0, together = 0, walls = 0;
    std::mutex sums;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        const Society& y = w.society;
        long secs = 0, all = 0, pairs = 0, within = 0;
        while (w.now < 2 * kDay) {
            const bool live = std::any_of(y.contacts.begin(), y.contacts.end(), [](const PoliceContact& k) {
                return k.stage != ContactStage::Over && k.stage != ContactStage::Transport && k.building == kNone;
            });
            s.advance(live ? 1 : 20);
            if (!live) continue;
            ++secs;
            std::vector<const Place*> here;
            // Who walks or works in a building is meant to be there; everybody else has no business inside.
            const auto indoors_ = [&](Id officer, const Place& p) {
                const Id house = s.houseAt(p.x, p.y);
                if (house == kNone) return false;
                const Id unit = at(w.people, officer).unit;
                return std::any_of(
                           y.beats.begin(), y.beats.end(),
                           [&](const Beat& b) { return b.person == officer && b.in.building == house && b.in.from >= 0; }) ||
                       std::any_of(y.contacts.begin(), y.contacts.end(),
                                   [&](const PoliceContact& k) {
                                       return k.stage != ContactStage::Over && k.building == house &&
                                              (k.unit == unit || std::count(k.helpers.begin(), k.helpers.end(), unit));
                                   }) ||
                       std::any_of(y.patients.begin(), y.patients.end(), [&](const Patient& q) {
                           return q.stage != CareStage::Over && q.in.building == house &&
                                  (q.unit == unit || q.officer == officer);
                       });
            };
            for (const auto& u : w.units)
                for (Id p : u.crew)
                    if (const Place& at_ = at(w.people, p).body.at; at_.kind == PlaceKind::Point) {
                        here.push_back(&at_);
                        if (!s.outside(at_.x, at_.y) && !indoors_(p, at_)) ++within;
                    }
            for (const auto& k : y.contacts)
                if (k.stage < ContactStage::Chase && k.building == kNone)
                    if (const Place& at_ = at(w.civilians, k.civilian).body.at; at_.kind == PlaceKind::Point)
                        here.push_back(&at_), within += !s.outside(at_.x, at_.y);
            all += sizeOf(here);
            for (size_t i = 0; i < here.size(); ++i) {
                for (size_t j = i + 1; j < here.size(); ++j)
                    pairs += std::hypot(here[i]->x - here[j]->x, here[i]->y - here[j]->y) < 0.4;
            }
        }
        std::lock_guard<std::mutex> lock(sums);
        seconds += secs, people += all, together += pairs, walls += within;
    };
    std::vector<std::thread> towns;
    for (const uint64_t seed : {3, 4, 5, 6}) towns.emplace_back(town, seed);
    for (auto& t : towns) t.join();
    std::printf("  %ld seconds, %ld places: %ld times two in one spot, %ld times in a wall\n", seconds, people, together, walls);
    CHECK(seconds > 2000 && people > 20000);
    CHECK(together * 1000 < people && walls * 1000 < people);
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
    std::atomic<int> arrested = 0, cared = 0, driven = 0;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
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
                if (p.stage == CareStage::Over) continue;
                if (p.civilian == kNone) { // an officer who was hurt
                    const Body& hurt = at(w.people, p.officer).body;
                    if (p.stage != CareStage::Riding) follow(officers, p.officer, hurt);
                    if (p.stage == CareStage::Riding) CHECK(hurt.at.is(PlaceKind::Vehicle, at(w.units, p.unit).vehicle));
                    if (p.stage == CareStage::Treating) follow(officers, p.medic, at(w.people, p.medic).body);
                    continue;
                }
                const Civilian& c = at(w.civilians, p.civilian);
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
            // Somebody may run in the first second of the approach, between two looks.
            CHECK(seen.count(ContactStage::Approach) || seen.count(ContactStage::Chase));
            CHECK(seen.count(ContactStage::Restrain) && seen.count(ContactStage::Escort));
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
        std::printf(
            "  %d arrests, %d treated, %d taken to hospital by ambulance, %d in custody; fastest anybody moved %.1f m/s in "
            "%d samples\n",
            arrests, treated, ridden, held, fastest, samples);
        arrested += arrests, cared += treated, driven += ridden;
        CHECK(sizeOf(w.society.custody) == w.society.stats.arrests || sizeOf(w.society.custody) + 1 == w.society.stats.arrests);
    };
    constexpr int kTowns = 4; // one town alone has anything from 1 to 39 arrests in these days
    std::vector<std::thread> others;
    for (int n = 1; n < kTowns; ++n) others.emplace_back(town, 3 + static_cast<uint64_t>(n));
    town(3);
    for (auto& o : others) o.join();
    CHECK(arrested >= 3 * kTowns && cared > 30 * kTowns && driven > 10 * kTowns);
}

/// Assemblies are peaceful unless some of those present choose otherwise, and nobody is detained for having been there.
void assembly() {
    int peaceful = 0, disorderly = 0, marches = 0, total = 0, unlawful = 0, there = 0;
    for (const uint64_t seed : {3, 4, 5, 6}) {
        Simulation s = city(seed);
        const World& w = s.w;
        std::map<Id, Seen> people;
        double marched = 0;
        int here = 0;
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
            marches += a.head > 100, here += a.head > 100;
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
        if (here) CHECK(marched > 100);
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

    // A group that has lost its leader keeps its mood, which decides how long it holds out in the next fight.
    Simulation group = city(4), same;
    CHECK(!group.w.regional.networks.empty());
    CrimeNetwork& n = group.w.regional.networks.front();
    n.leader = kNone, n.dead = 0, n.morale = 0.2, n.fatigue = 0.7;
    CHECK(same.load(group.save()).empty());
    CHECK(same.w.regional.networks.front().morale == 0.2 && same.w.regional.networks.front().fatigue == 0.7);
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
    std::set<Response> responses;
    std::set<Formation> shapes;
    int led = 0, orders = 0, places = 0, inPlace = 0;
    int teams = 0, changed = 0, yielded = 0, armed = 0, mistaken = 0, reviewed = 0, walls = 0, recorded = 0, saved = 0;
    double fastest = 0;
    std::mutex sums;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        for (auto& p : s.w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4;
        const World& w = s.w;
        std::map<Id, Seen> officers;
        std::map<std::pair<Id, Id>, std::set<Response>> each;
        std::set<Response> chosen;
        std::set<Formation> formed;
        std::map<Id, Seen> leaders;
        std::map<Id, SimTime> ordered;
        int slots = 0, near = 0;
        double quick = 0;
        int kept = 0;
        bool together = false;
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
                    chosen.insert(v.response);
                    double x, y, h;
                    s.bodyPosition(at(w.people, v.officer).body, x, y, h);
                    if (const auto p = officers.find(v.officer); p != officers.end() && w.now - p->second.t == 1)
                        quick = std::max(quick, std::hypot(x - p->second.x, y - p->second.y));
                    officers[v.officer] = {x, y, w.now};
                    if (v.sees) { // only what is in plain view
                        double a, b;
                        s.bodyPosition(at(w.civilians, k.civilian).body, a, b, h);
                        const bool device =
                            std::any_of(w.society.supports.begin(), w.society.supports.end(), [&](const Support& q) {
                                return q.incident == k.incident && q.kind == Specialism::Technical && q.up;
                            }); // or what a drone shows them
                        CHECK(device || std::hypot(x - a, y - b) < 90);
                    }
                }
                together |= !k.helpers.empty();
                formed.insert(k.formation);
                if (k.order == LeaderOrder::MoveUp && k.coordinator != kNone) { // whoever says so goes as well
                    const Place& me = at(w.people, k.coordinator).body.at;
                    Seen& was = leaders[k.coordinator];
                    SimTime& said = ordered[k.coordinator]; // time under other orders in between is no standing still
                    const bool still = w.now - said <= 1;
                    said = w.now;
                    if (!was.t || !still || std::hypot(me.x - was.x, me.y - was.y) > 1) was = {me.x, me.y, w.now};
                    CHECK(w.now - was.t < 25);
                }
                CHECK(k.coordinator != kNone || k.order == LeaderOrder::None); // nobody gives orders without a leader
                std::vector<size_t> fit;
                for (size_t n = 0; n < k.views.size(); ++n)
                    if (!k.views[n].hurt) fit.push_back(n);
                for (size_t n : fit)
                    if (Point2 spot; s.formationSpot(k, fit, k.views[n].officer, spot)) {
                        const Place& me = at(w.people, k.views[n].officer).body.at;
                        ++slots, near += std::hypot(me.x - spot.x, me.y - spot.y) < 2.5;
                        CHECK(s.outside(spot.x, spot.y));
                    }
                if (kept < 1 && k.views.size() > 1 && (w.now - k.since) >= 9) { // a save in the middle of it
                    ++kept;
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
        const std::lock_guard<std::mutex> hold(sums);
        responses.insert(chosen.begin(), chosen.end());
        shapes.insert(formed.begin(), formed.end());
        led += w.society.stats.coordinated, orders += w.society.stats.orders, places += slots, inPlace += near;
        fastest = std::max(fastest, quick), saved += kept, teams += together;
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
    };
    std::atomic<uint64_t> next = 1;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 9;) town(seed);
        });
    for (auto& x : all) x.join();
    for (const auto& [what, n] : outcomes) std::printf("  %s: %d\n", what.c_str(), n);
    std::printf(
        "  %d gave up, %d misread, force against %d, %d decisions on record, %d reviewed, %d officers changed their mind; "
        "fastest %.1f m/s, %d towns with help, %d saved, %d walls\n",
        yielded, mistaken, armed, recorded, reviewed, changed, fastest, teams, saved, walls);
    CHECK(yielded > 15 && mistaken > 0 && yielded > armed && teams > 2 && changed > 60 && saved > 5 && walls > 0);
    CHECK(responses.size() >= 6 && outcomes.size() >= 3 && fastest < 8);
    std::printf("  %d led by one of the officers, %d orders, %d shapes; near their place in %d of %d looks\n", led, orders,
                sizeOf(shapes), inPlace, places);
    CHECK(led > 0 && orders >= led && shapes.size() >= 4 && inPlace * 3 > places && places > 50);
}

/// A building on fire is left, by most people quickly, and nobody is still waiting in the street once it is over.
void alarm() {
    Simulation s = city(5);
    World& w = s.w;
    s.advance(kDay + 3 * kHour); // at night most people are at home
    Id type = kNone, building = kNone;
    for (Id t = 0; t < sizeOf(w.scenario.incidentTypes); ++t)
        if (at(w.scenario.incidentTypes, t).key == "fire") type = t;
    std::vector<int> inside(w.buildings.size()); // patients in a hospital stay in bed
    for (const auto& c : w.civilians)
        if (c.inside != kNone && c.state == CivilianState::Home) ++inside[static_cast<size_t>(c.inside)];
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
    std::set<std::string> seen;
    size_t attendedAll = 0;
    int onAll = 0, callers = 0, accounts = 0;
    std::mutex sums;
    const auto shift = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        s.advance(7 * kHour);
        std::map<Id, std::array<double, 2>> last;
        std::map<Id, SimTime> since;
        std::set<Id> attended;
        int on = 0, idle = 0, jumps = 0, inside = 0, talking = 0, faraway = 0;
        std::string half;
        EntityBudget all;
        all.radius = 1e9, all.maxPeople = all.maxVehicles = 1 << 20;
        for (int i = 0; i < 9 * kHour; ++i) {
            s.advance(1);
            if (half.empty() &&
                std::any_of(w.society.beats.begin(), w.society.beats.end(), [](const Beat& b) { return b.step > 3; }))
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
                    const auto beat = std::find_if(w.society.beats.begin(), w.society.beats.end(),
                                                   [&](const Beat& b) { return b.person == p; });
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
                            if (v.mover != kNone || (v.place.kind != PlaceKind::Space && v.place.kind != PlaceKind::Point))
                                continue;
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
                    if (j.find("\"doing\":\"" + std::string(k) + '"') != std::string::npos) {
                        const std::lock_guard<std::mutex> hold(sums);
                        seen.insert(k);
                    }
            }
        }
        const SocietyStats& t = w.society.stats;
        std::printf(
            "  %zu incidents attended, %d callers waited, %d accounts, %d chats; %d officer seconds on foot, %d without a task, "
            "%d with somebody, %d jumps, %d in a car, %d far away\n",
            attended.size(), t.callers, t.accounts, t.chats, on, idle, talking, jumps, inside, faraway);
        {
            const std::lock_guard<std::mutex> hold(sums);
            attendedAll += attended.size(), onAll += on, callers += t.callers, accounts += t.accounts;
        }
        CHECK(t.accounts * 2 >= t.callers);
        CHECK(idle * 50 < on);
        CHECK(talking * 20 > static_cast<int>(attended.size()) * 60);
        CHECK(jumps == 0);
        CHECK(inside == 0);
        CHECK(faraway == 0);
        Simulation again = city(seed);
        CHECK(!half.empty() && again.load(half).empty());
        again.advance(w.now - again.w.now);
        CHECK(again.save() == s.save());
        s.advance(2 * kDay);
        for (const auto& c : w.civilians) // nobody waits for ever
            if (const Character& p = w.society.people[static_cast<size_t>(c.id)]; p.errand == Errand::Report) {
                const Incident& inc = at(w.incidents, p.task);
                const bool calling =
                    inc.status == IncidentStatus::Undetected && inc.reported > w.now && inc.reported <= w.now + 60;
                CHECK(calling || inc.status == IncidentStatus::Reported || inc.status == IncidentStatus::OnScene);
            }
    };
    std::vector<std::thread> towns;
    for (uint64_t seed = 7; seed < 11; ++seed) towns.emplace_back(shift, seed);
    for (auto& t : towns) t.join();
    CHECK(accounts * 2 >= callers);
    CHECK(attendedAll > 10 && onAll > 10000 && callers > 6);
    CHECK(seen.size() == 6);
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
    while (w.now < 56 * kDay) {
        s.advance(kDay);
        for (const auto& c : w.civilians) { // whoever drives a car that is not theirs has their own back at the end of the way
            CHECK(c.body.car >= kNone && c.body.car < sizeOf(w.vehicles));
            if (c.state == CivilianState::Home && c.body.car != kNone) CHECK(at(w.vehicles, c.body.car).owner == c.id);
        }
    }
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
    std::mutex sums;
    std::atomic<int> next = 0;
    std::vector<std::thread> all; // four towns of each kind, for what is rare
    for (int n = 0; n < 4; ++n)
        all.emplace_back([&] {
            for (int k; (k = next++) < 8;) {
                const bool honest = k % 2 == 0;
                const Town one = years(8 + static_cast<uint64_t>(k / 2), honest ? 0.95 : 0.3, honest ? 0.9 : 0.25,
                                       honest ? "principled services" : "corrupt services");
                std::lock_guard<std::mutex> lock(sums);
                (honest ? good : poor) += one;
            }
        });
    for (auto& x : all) x.join();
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

/// The Acts are data that decide something. What they forbid can still happen, and then it is on record, but not in view.
void law() {
    { // a section without a rule of the engine is refused, and so is one about unknown agencies
        for (const auto& [from, to] : {std::pair{"\"rule\": \"detention_hours\"", "\"rule\": \"good_manners\""},
                                       std::pair{"\"federal_police\"", "\"nobody\""}}) {
            std::string text = slurp("town12.json");
            const size_t at_ = text.find(from, text.find("\"legislation\""));
            CHECK(at_ != std::string::npos);
            text.replace(at_, std::string(from).size(), to);
            Scenario s;
            CHECK(loadScenario(text, slurp("incident_types.json"), s).find("section '") != std::string::npos);
        }
    }
    const auto key = [](const World& w, Id a) { return at(w.agencies, a).key; };
    {
        Simulation s = city(1);
        World& w = s.w;
        // An ordinary crime beside Parliament is a matter for the city's police, however serious. A threat to the state is not.
        for (const auto& d : w.districts)
            for (const char* type :
                 {"property_crime", "violent_crime", "armed_incident", "civil_disturbance", "security_threat"}) {
                Incident inc;
                inc.type = inc.reportedType = s.typeIndex(type);
                inc.district = d.id;
                inc.severity = inc.reportedSeverity = 0.95;
                const auto claims = s.jurisdictionFor(inc);
                CHECK(!claims.empty() && claims[0].primary);
                const bool national = std::string(type) == "security_threat";
                for (const auto& c : claims)
                    if (c.primary) CHECK((key(w, c.agency) == "federal_police") == national);
            }
        // The law decides that and not the mandate an agency writes for itself.
        at(w.agencies, 3).jurisdiction.push_back({{"property_crime"}, {"civic"}, {}, true});
        CHECK(key(w, 3) == "federal_police");
        Incident inc;
        inc.type = inc.reportedType = s.typeIndex("property_crime"), inc.district = 4;
        CHECK(at(w.districts, 4).kind == DistrictKind::Civic &&
              key(w, s.jurisdictionFor(inc)[0].agency) == "metropolitan_police");
        const double before = s.lawful("detention_hours", 0);
        CHECK(before == 24 && s.lawful("good_manners", 7) == 7);
    }
    { // Goods that were smuggled turn up in cases of the city police. That makes them federal, and somebody has to notice it.
        int all = 0, moved = 0, kept = 0, together = 0;
        for (uint64_t seed : {3, 4}) {
            Simulation s = city(seed);
            World& w = s.w;
            std::set<Id> cases;
            for (int day = 0; day < 40; ++day) {
                for (const auto& f : w.society.cases)
                    if (f.stage == CaseStage::Open && !f.known && sizeOf(cases) < 14 && key(w, f.agency) == "metropolitan_police")
                        for (auto& o : w.society.offences)
                            if (o.incident == f.incident) o.kind = OffenceKind::Smuggling, cases.insert(f.id);
                s.advance(kDay);
            }
            for (Id id : cases) {
                const Case& f = at(w.society.cases, id);
                const bool federal = s.section("federal_offence", "", &at(w.agencies, f.agency)) != nullptr;
                CHECK(at(w.investigations, f.investigation).agency == f.agency);
                moved += federal, kept += f.withheld, together += !federal && f.partner != kNone;
                if (f.withheld)
                    CHECK(std::any_of(w.law.breaches.begin(), w.law.breaches.end(),
                                      [&](const Breach& b) { return b.incident == f.incident && b.section == "FSA 2"; }));
            }
            all += sizeOf(cases);
        }
        std::printf("  %d cases of smuggling with the city police: %d handed over, %d joint, %d kept against the law\n", all,
                    moved, together, kept);
        CHECK(all == 28 && moved > 8 && moved < 28);
    }
    // Months in several towns.
    struct Sum {
        int transfers = 0, joint = 0, refused = 0, granted = 0, breaches = 0, found = 0, over = 0, held = 0, lent = 0;
    } sum;
    std::mutex m;
    const auto months = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        if (seed % 2) { // services in which fewer people care about the rules
            for (auto& p : w.people) p.integrity *= 0.4;
            for (auto& o : w.officials) o.integrity *= 0.4;
            for (auto& a : w.agencies) a.culture = 0.25;
            for (auto& act : w.scenario.legislation) // and under a law that gives investigators less time
                for (auto& x : act.sections)
                    if (x.rule == "detention_hours") x.value = 6;
        }
        for (auto& n : w.regional.networks) n.influence = 1;
        Sum k;
        std::set<std::pair<Id, Id>> seen;
        while (w.now < 30 * kDay) {
            s.advance(10 * kMinute);
            for (Id i : w.activeIncidents) {
                const Incident& inc = at(w.incidents, i);
                if (typeOf(w, i) != "public_disturbance" || inc.reportedType != inc.type || inc.arrived) continue;
                for (Id a : inc.assisting) {
                    if (!at(w.agencies, a).can[static_cast<size_t>(Capability::Patrol)] || !seen.insert({i, a}).second) continue;
                    bool basis = inc.reportedSeverity >= s.lawful("immediate_danger", 1) || s.emergency();
                    for (const auto& p : w.law.pleas)
                        basis |= p.kind == PleaKind::Assistance && p.from == inc.lead && p.to == a &&
                                 p.state != PleaState::Refused && p.crews > 0 && (p.incident == kNone || p.incident == i);
                    for (const auto& p : w.protocols) basis |= p.lead == inc.lead && p.other == a;
                    for (const auto& j : w.jointOperations) basis |= j.a == inc.lead || j.b == inc.lead;
                    for (const auto& c : w.society.contacts)
                        basis |= c.incident == i && c.asked; // an officer there called for help
                    CHECK(basis); // nobody works in another service's matter without a reason in the law
                    ++k.lent;
                }
            }
            const std::string view = w.now % kDay < 10 * kMinute ? stateJson(s) : "";
            if (!view.empty())
                for (const auto& b : w.law.breaches)
                    if (!b.found && std::none_of(w.law.breaches.begin(), w.law.breaches.end(),
                                                 [&](const Breach& o) { return o.found && o.text == b.text; }))
                        CHECK(view.find(b.text) == std::string::npos);
        }
        for (const auto& p : w.law.pleas) {
            k.transfers += p.kind == PleaKind::Transfer && p.state == PleaState::Granted;
            k.joint += p.kind == PleaKind::Joint;
            k.refused += p.state == PleaState::Refused, k.granted += p.state != PleaState::Refused;
            if (p.kind == PleaKind::Transfer && p.state == PleaState::Granted) {
                const Case& f = at(w.society.cases, p.file);
                CHECK(at(w.investigations, f.investigation).agency == f.agency &&
                      s.section("federal_offence", "", &at(w.agencies, f.agency)));
            }
        }
        for (const auto& b : w.law.breaches) ++k.breaches, k.found += b.found > 0;
        for (const auto& h : w.society.custody) {
            ++k.held;
            if (h.extended >= 100) ++k.over;
            const SimTime limit = static_cast<SimTime>(s.lawful("detention_hours", 0) * kHour);
            if (h.stage == CustodyStage::Held) CHECK(h.until - h.since <= limit || h.extended >= 100);
        }
        for (const auto& f : w.society.cases) { // federal offences aside, no case is federal, however serious
            const Offence* o = nullptr;
            for (const auto& x : w.society.offences)
                if (x.incident == f.incident) o = &x;
            if (o && !s.section("federal_offence", kOffenceNames[idx(o->kind)]) && typeOf(w, f.incident) != "security_threat")
                CHECK(key(w, f.agency) != "federal_police");
        }
        std::lock_guard g(m);
        sum.transfers += k.transfers, sum.joint += k.joint, sum.refused += k.refused, sum.granted += k.granted;
        sum.breaches += k.breaches, sum.found += k.found, sum.over += k.over, sum.held += k.held, sum.lent += k.lent;
    };
    std::vector<std::thread> towns;
    for (uint64_t seed = 21; seed < 27; ++seed) towns.emplace_back(months, seed);
    for (auto& t : towns) t.join();
    std::printf(
        "  6 towns, 30 days: %d requests agreed, %d declined, %d cases handed over, %d joint, %d crews lent, %d breaches, %d "
        "found; %d of %d held too long\n",
        sum.granted, sum.refused, sum.transfers, sum.joint, sum.lent, sum.breaches, sum.found, sum.over, sum.held);
    CHECK(sum.granted > 10 && sum.refused > 3 && sum.joint > 0);
    CHECK(sum.breaches > 0 && sum.found < sum.breaches && sum.over > 0 && sum.over * 5 < sum.held);
}

/// More than the services can answer: assistance, an emergency that ends by itself, and a report on it.
void emergency() {
    std::atomic<long> planned = 0, fast = 0;
    const auto overrun = [&](uint64_t seed, int answer) {
        Simulation s = city(seed);
        World& w = s.w;
        s.advance(9 * kHour);
        bool saved = false;
        for (int wave = 0; wave < 90 * 6; ++wave) {
            for (int k = 0; k < 10 && wave < 60; ++k)
                CHECK(s.apply({0, CommandType::TriggerIncident, s.typeIndex(k % 2 ? "property_crime" : "public_disturbance"),
                               (wave + k) % sizeOf(w.districts), kNone, 0.4})
                          .empty());
            s.advance(10 * kMinute);
            for (const auto& m : w.movers) { // no vehicle is planned to go faster than it can, wherever the way leads
                if (!m.active || m.mode != TravelMode::Drive || m.vehicle == kNone) continue;
                const double top = vehicleSpec(at(w.vehicles, m.vehicle).kind).top;
                for (size_t k = 1; k < m.trafficMotion.size(); ++k) {
                    const TrafficKnot &p = m.trafficMotion[k - 1], &q = m.trafficMotion[k];
                    planned += 1, fast += q.metres - p.metres > top * (q.time - p.time) + 0.01;
                }
            }
            for (auto& r : w.requests)
                if (r.open && r.kind == RequestKind::Emergency && answer >= 0)
                    CHECK(s.apply({0, CommandType::DecideRequest, r.id, answer, kNone, 0}).empty());
            if (s.emergency() && !saved) {
                saved = true;
                Simulation t;
                CHECK(t.load(s.save()).empty());
                t.advance(2 * kHour);
                Simulation u;
                CHECK(u.load(s.save()).empty());
                for (int k = 0; k < 12; ++k) u.advance(10 * kMinute);
                CHECK(t.stateHash() == u.stateHash() && t.emergency());
            }
        }
        int standing = 0, asked = 0;
        for (const auto& p : w.law.pleas) {
            standing += p.kind == PleaKind::Assistance && p.incident == kNone && p.state != PleaState::Refused;
            asked += p.kind == PleaKind::Emergency;
        }
        CHECK(standing > 0 && asked > 0);
        for (const auto& e : w.law.emergencies) CHECK(e.until - e.since <= 3 * kDay && (e.ended || w.now < e.until));
        const size_t declared = w.law.emergencies.size();
        s.advance(16 * kDay);
        for (const auto& e : w.law.emergencies) CHECK(e.ended && e.reviewed);
        std::printf("  overrun, %s: %d standing requests, %d applications, %d declarations%s\n",
                    answer < 0 ? "minister silent"
                    : answer   ? "minister agrees"
                               : "minister declines",
                    standing, asked, static_cast<int>(declared), declared && w.law.emergencies[0].justified ? ", justified" : "");
        CHECK(answer ? declared > 0 : declared == 0);
        if (declared) CHECK(w.law.emergencies[0].by == (answer > 0 ? "the Director" : "the vice-minister"));
    };
    std::thread a(overrun, 31, 1), b(overrun, 32, 0), c(overrun, 33, -1);
    a.join(), b.join(), c.join();
    std::printf("  %ld stretches driven, %ld faster than the vehicle can go\n", planned.load(), fast.load());
    CHECK(planned > 1000 && fast == 0);
}

/// Pausing, watching second by second and skipping days lead to the same town.
void pace() {
    Simulation a = city(6), b = city(6);
    for (int k = 0; k < 9; ++k) a.advance(kDay);
    Rng r{5};
    while (b.w.now < 9 * kDay) b.advance(std::min<SimTime>(9 * kDay - b.w.now, 1 + r.index(400)));
    CHECK(a.stateHash() == b.stateHash() && a.w.society.stats.contacts > 20);
}

/// Groups that go on for years, and what they do against the state. The groups are made as active as they can be.
void plots() {
    std::atomic<int> weapons = 0, joined = 0, disrupted = 0, slow = 0, sabotage = 0, missed = 0, federal = 0, fatal = 0,
                     cases = 0, unknown = 0, clashes = 0;
    std::map<std::string, int> kinds;
    std::mutex sums;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        Society& y = w.society;
        CHECK(y.radical != kNone && y.external != kNone && y.radical != y.external);
        std::map<Id, SimTime> watched; // calls to a service whose computers are out
        std::set<Id> counted;
        bool saved = false, critical = false;
        while (w.now < 30 * kDay) {
            for (auto& p : y.patients) // one victim in every town is beyond help, so that there is a homicide to look into
                for (const auto& o : y.offences)
                    if (!critical && p.stage == CareStage::Waiting && o.stage == OffenceStage::Done && p.civilian != kNone &&
                        o.kind == OffenceKind::Assault && o.victim == p.civilian)
                        p.harm = 0.99, critical = true;
            for (Id n : {y.external, y.radical}) at(w.regional.networks, n).influence = 1;
            for (auto& n : w.regional.networks) n.funds = std::max(n.funds, 20000.0);
            for (auto& o : y.offences)
                if (o.stage == OffenceStage::Planned && o.kind == OffenceKind::Assault) o.severity = 1;
            const bool busy = !y.disruptions.empty() && y.disruptions.back().until > w.now;
            s.advance(busy ? kMinute : 10 * kMinute - w.now % (10 * kMinute));
            const auto known = [&](const Place& p) {
                return p.kind != PlaceKind::Point || (p.id >= 0 && p.id < sizeOf(w.nodes));
            };
            for (const auto& c : w.civilians) CHECK(known(c.body.at));
            for (const auto& p : w.people) CHECK(known(p.body.at));
            for (const auto& p : y.patients) // nobody gets up from the stretcher because the shift is over
                if (p.officer != kNone && p.stage != CareStage::Over && p.stage != CareStage::Riding)
                    CHECK(at(w.people, p.officer).body.at.kind == PlaceKind::Point);
            for (Id id : w.activeIncidents) {
                const Incident& i = at(w.incidents, id);
                bool out = false;
                for (const auto& d : y.disruptions) out |= d.agency == i.lead && d.from < i.reported && d.until > w.now;
                if (!out || i.status != IncidentStatus::Reported || i.disputed || w.now - i.reported > 6 * kMinute) continue;
                CHECK(i.units.empty()); // by telephone it takes longer
                slow += counted.insert(id).second;
            }
            if (w.now % kDay == 0) {
                for (Id n = 0; n < sizeOf(w.regional.networks); ++n) {
                    const auto& m = at(w.regional.networks, n).members;
                    CHECK(m.size() <= 12 && std::set<Id>(m.begin(), m.end()).size() == m.size());
                    for (Id c : m) CHECK(at(y.people, c).network == n);
                }
                int belong = 0, listed = 0;
                for (const auto& p : y.people) belong += p.network != kNone;
                for (const auto& n : w.regional.networks) listed += sizeOf(n.members);
                CHECK(belong == listed);
                const std::string view = stateJson(s);
                for (const char* secret : {"\"radical\"", "\"arms\"", "\"funds\"", "\"network\"", "\"offender\""})
                    CHECK(view.find(secret) == std::string::npos);
            }
            if (!saved && !y.disruptions.empty()) {
                saved = true;
                Simulation copy;
                CHECK(copy.load(s.save()).empty());
                Simulation same = copy;
                s.advance(6 * kHour), copy.advance(6 * kHour);
                CHECK(s.save() == copy.save());
            }
        }
        std::lock_guard<std::mutex> lock(sums);
        for (const auto& o : y.offences) {
            if (o.stage != OffenceStage::Done) continue;
            if (o.fatal) {
                ++fatal;
                CHECK(at(w.civilians, o.victim).state == CivilianState::Deceased);
                CHECK(o.incident != kNone);
            }
            if (o.kind <= OffenceKind::Disorder) continue;
            ++kinds[kOffenceNames[idx(o.kind)]];
            unknown += o.incident == kNone;
            const Case* f = nullptr;
            for (const auto& x : y.cases)
                if (o.incident != kNone && x.incident == o.incident) f = &x;
            if (o.kind == OffenceKind::Sabotage && o.incident != kNone) ++sabotage;
            if (!f) continue;
            ++cases;
            federal += f->agency != kNone && s.section("federal_offence", kOffenceNames[idx(o.kind)], &at(w.agencies, f->agency));
        }
        missed += y.stats.takenForFailure, clashes += y.stats.contradictions, disrupted += y.stats.disruptions;
        joined += y.stats.joinedGroups;
        for (const auto& n : w.regional.networks) weapons += n.arms;
    };
    std::vector<std::thread> all;
    for (int part = 0; part < 3; ++part)
        all.emplace_back([&, part] {
            for (int seed = 1 + part; seed <= 12; seed += 3) town(static_cast<uint64_t>(seed));
        });
    for (auto& t : all) t.join();
    for (const auto& [kind, n] : kinds) std::printf("  %s %d,", kind.c_str(), n);
    std::printf(
        "\n  %d never reported, %d cases of which %d are with a federal service; %d disruptions with %d slow calls; sabotage "
        "reported %d, taken for a failure %d; %d died of an assault; %d weapons, %d joined a group, %d assessments clash\n",
        +unknown, +cases, +federal, +disrupted, +slow, +sabotage, +missed, +fatal, +weapons, +joined, +clashes);
    CHECK(kinds.size() == 6 && unknown > 10 && cases > 20 && federal > cases / 2 && federal < cases);
    CHECK(disrupted > 5 && slow > 5 && sabotage > missed && missed > 0 && fatal > 0 && weapons > 3 && joined > 5 && clashes > 5);
}

/// The scenarios A to M of the alpha, looked for in towns that nobody steers. Only H and J are set up: more calls than the city's
/// police can answer. What is found is printed; no single town has to show everything, and none may succeed at everything.
void acceptance() {
    std::mutex sums;
    std::map<std::string, std::map<uint64_t, int>> seen;
    std::map<std::string, std::string> example;
    const auto note = [&](const char* scenario, uint64_t seed, const std::string& text) {
        std::lock_guard g(sums);
        if (!seen[scenario][seed]++ && !example.count(scenario)) example[scenario] = text;
    };
    const auto name = [](Id civilian) { return "resident " + std::to_string(civilian); };
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        const Society& y = w.society;
        const int days = 16;
        std::map<Id, std::set<int>> acts;    // of officers in each building on the first full day
        std::map<Id, std::set<int>> outside; // where each officer has been since they were last inside
        std::map<Id, std::string> known;
        std::set<Id> hidden;
        bool saved = false;
        int trips = 0;
        for (const auto& p : w.people) known[p.id] = p.name;
        while (w.now < days * kDay) {
            s.advance(5 * kMinute);
            if (w.now > kDay && w.now <= 2 * kDay)
                for (const auto& i : y.stays)
                    if (i.who % 4 == 2) acts[i.building].insert(i.act);
            if (w.now <= 3 * kDay)
                for (const auto& p : w.people) {
                    if (!p.onDuty) continue;
                    auto& way = outside[p.id];
                    if (p.body.at.kind != PlaceKind::Building) {
                        if (!way.empty()) way.insert(p.body.at.kind == PlaceKind::Point ? 2 : 1);
                    } else {
                        trips += way.count(1) && way.count(2);
                        way = {0};
                    }
                    CHECK(p.name == known[p.id]);
                }
            for (const auto& o : y.offences)
                if (o.stage == OffenceStage::Done && o.incident == kNone && w.now - o.t > 2 * kHour) hidden.insert(o.id);
            if (!saved)
                for (const auto& op : y.operations)
                    if (op.stage == OpStage::Encounter || op.stage == OpStage::Travel) {
                        saved = true;
                        Simulation a, b;
                        const std::string text = s.save();
                        CHECK(a.load(text).empty() && b.load(text).empty());
                        a.advance(12 * kHour);
                        for (int k = 0; k < 144; ++k) b.advance(5 * kMinute);
                        CHECK(a.stateHash() == b.stateHash());
                        const Operation& later = at(a.w.society.operations, op.id);
                        CHECK(later.stage == OpStage::Over);
                        note("L", seed,
                             "saved while crews were under way; it ended the same way twice: " +
                                 std::string(kOpResultNames[idx(later.result)]));
                        break;
                    }
            if (w.now == 7 * kDay) {
                CHECK(w.days.size() >= 6 && !y.offences.empty() && w.incidents.size() > 50);
                for (const auto& a : w.agencies) CHECK(std::isfinite(a.balance) && a.reputation >= 0 && a.reputation <= 1);
                for (const auto& c : w.civilians) CHECK(std::isfinite(c.body.at.x) && std::isfinite(c.body.at.y));
                note("M", seed,
                     std::to_string(w.incidents.size()) + " incidents and " + std::to_string(y.stats.arrests) +
                         " arrests in seven days without the player");
            }
        }
        for (const auto& [building, set] : acts) {
            std::string all;
            for (int a : set) all += std::string(all.empty() ? "" : ", ") + kIndoorActNames[a];
            int needed = 0;
            for (const char* a : {"listen", "equip", "record", "rest"})
                needed += std::any_of(set.begin(), set.end(), [&](int x) { return kIndoorActNames[x] == std::string(a); });
            if (needed == 4) note("A", seed, at(w.buildings, building).name + ": " + all);
        }
        if (trips > 20) note("K", seed, std::to_string(trips) + " times an officer left a building, drove, walked and came back");
        for (Id id : hidden) {
            const Offence& o = at(y.offences, id);
            if (o.incident == kNone || o.kind > OffenceKind::VehicleTheft) continue;
            const double hours = static_cast<double>(at(w.incidents, o.incident).reported - o.t) / kHour;
            note("B", seed,
                 std::string(kOffenceNames[idx(o.kind)]) + " known to nobody for " + std::to_string(int(hours)) + " hours");
        }
        int well = 0, badly = 0;
        for (const auto& op : y.operations) {
            if (op.stage != OpStage::Over) continue;
            const Case& f = at(y.cases, op.file);
            const bool taken = op.result == OpResult::Arrested || op.result == OpResult::Surrendered;
            (taken ? well : badly)++;
            CHECK((op.commander != kNone && op.granted) || !taken);
            CHECK(op.incident == kNone || typeOf(w, op.incident) == "arrest_operation");
            if (taken) note("C", seed, name(op.suspect) + " after " + std::to_string(f.clues.size()) + " clues");
        }
        for (const auto& k : y.contacts)
            if (k.purpose == Purpose::Arrest && k.stage == ContactStage::Over && !k.force && !k.ran && !k.hurt &&
                std::any_of(y.custody.begin(), y.custody.end(), [&](const Custody& c) { return c.civilian == k.civilian; }))
                note("D", seed, name(k.civilian) + ": " + k.outcome);
        for (const auto& a : y.assemblies) {
            if (a.phase != AssemblyPhase::Over) continue;
            const std::string text = std::to_string(a.peak) + " people for " + kCauseLabels[idx(a.cause)];
            if (!a.disorder && !a.unlawful && a.peak >= 10) {
                // Nobody is taken away for being there: only for an act of their own, or on a warrant for an older one.
                for (const auto& k : y.contacts)
                    if (k.incident == a.incident && k.outcome == "taken to a station")
                        CHECK(k.file != kNone || (k.offence != kNone && at(y.offences, k.offence).offender == k.civilian));
                note("F", seed, text);
            }
            if (a.disorder) note("G", seed, text + ", " + std::to_string(a.unlawful) + " unlawful acts");
        }
        for (const auto& f : y.cases)
            for (const auto& o : y.offences)
                if (o.incident == f.incident && s.section("federal_offence", kOffenceNames[idx(o.kind)]) &&
                    s.section("federal_offence", "", &at(w.agencies, f.agency)))
                    note("I", seed, std::string(kOffenceNames[idx(o.kind)]) + " with " + at(w.agencies, f.agency).shortName);
        std::lock_guard g(sums);
        std::printf("  town %d: %d planned arrests made, %d not; %d cases solved, %d given up\n", static_cast<int>(seed), well,
                    badly, y.stats.charged, y.stats.unsolved);
    };
    const auto tense = [&](uint64_t seed) { // people with short tempers, and officers who meet them
        Simulation s = city(seed);
        for (auto& p : s.w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4;
        for (auto& act : s.w.scenario.legislation) // under an Act that sends lesser harm to the independent body, too
            for (auto& x : act.sections)
                if (x.rule == "independent_harm") x.value = 0.1;
        for (int day = 0; day < 32; ++day) s.advance(kDay);
        for (const auto& a : s.w.society.assemblies)
            if (a.disorder)
                note("G", seed,
                     std::to_string(a.peak) + " people, " + std::to_string(a.unlawful) + " unlawful acts, each by one of them");
        for (const auto& q : s.w.society.inquiries)
            if (q.independent && q.closed && q.truth == Nature::Mistake)
                note("E", seed,
                     std::string(kAboutLabels[idx(q.about)]) +
                         " out of a wrong assessment; the finding: " + kNatureLabels[idx(q.finding)]);
    };
    const auto crowded = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        s.advance(9 * kHour);
        int most = 0;
        for (int wave = 0; wave < 72; ++wave) {
            for (int k = 0; k < 8 && wave < 36; ++k)
                CHECK(s.apply({0, CommandType::TriggerIncident, s.typeIndex(k % 2 ? "property_crime" : "public_disturbance"),
                               (wave + k) % sizeOf(w.districts), kNone, 0.4})
                          .empty());
            s.advance(10 * kMinute);
            int without = 0;
            for (Id i : w.activeIncidents) without += at(w.incidents, i).units.empty();
            most = std::max(most, without);
        }
        if (most > 10) note("J", seed, std::to_string(most) + " calls at once without a crew");
        for (const auto& p : w.law.pleas)
            if (p.kind == PleaKind::Assistance && p.state != PleaState::Refused && p.to != kNone && p.crews > 0 &&
                at(w.agencies, p.from).key == "metropolitan_police" && at(w.agencies, p.to).key == "provincial_police")
                note("H", seed, std::to_string(p.crews) + " provincial crews under " + p.section);
    };
    std::vector<std::thread> towns;
    for (uint64_t seed = 41; seed < 45; ++seed) towns.emplace_back(town, seed);
    for (auto& t : towns) t.join();
    towns.clear();
    for (uint64_t seed = 51; seed < 53; ++seed) towns.emplace_back(crowded, seed);
    for (uint64_t seed = 61; seed < 63; ++seed) towns.emplace_back(tense, seed);
    for (auto& t : towns) t.join();
    for (char c = 'A'; c <= 'M'; ++c) {
        const std::string k(1, c);
        std::printf("  %s: in %d towns; %s\n", k.c_str(), sizeOf(seen[k]), example.count(k) ? example[k].c_str() : "NOT SEEN");
        CHECK(!seen[k].empty());
    }
}

/// Operations Mode: one operation after the other, each with a beginning that somebody can watch, in a city that keeps what
/// they cost.
void operations() {
    std::array<std::atomic<int>, 3> kinds{}, dangerous{};
    std::atomic<int> led = 0, calm = 0, held = 0, hurt = 0, stillHurt = 0, indoors = 0, teams = 0;
    std::set<Id> leaders;
    std::mutex lock;
    Command begin;
    begin.type = CommandType::BeginCampaign;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed, seed % 3 ? Profile::Action : Profile::HighIntensity);
        World& w = s.w;
        s.advance((9 + static_cast<SimTime>(seed)) * kHour);
        CHECK(s.save().find("\"campaign\"") == std::string::npos); // the living city knows nothing of it
        CHECK(campaignJson(s) == "null");
        CHECK(s.apply(begin).empty() && !s.apply(begin).empty());
        // The encounters of the living city, one kind after the other; `engagements` is about the fights between sides.
        const auto next = [&](Id kind) {
            Command c;
            c.type = CommandType::OperationsSetting, c.a = static_cast<Id>(CampaignSetting::Kind), c.x = kind;
            CHECK(s.apply(c).empty());
        };
        next(static_cast<Id>(seed % 3));
        Id before = kNone;
        std::set<Id> wounded;
        SimTime loaded = 0;
        const SimTime limit = w.now + 3 * kDay;
        while (w.now < limit) {
            s.advance(5);
            const auto& all = w.campaign.missions;
            if (all.empty()) continue;
            const Mission& m = all.back();
            if (m.id != before) {
                before = m.id;
                next(static_cast<Id>((seed + static_cast<uint64_t>(m.id) + 1) % 3));
                for (Id p : wounded) stillHurt += at(w.people, p).status == PersonStatus::Injured;
                CHECK(m.stage == MissionStage::Approach && !m.name.empty() && !m.task.empty() && m.began <= w.now);
                CHECK(m.district != kNone && m.level >= 0 && m.level <= 1);
                if (all.size() > 1) {
                    const Mission& last = all[all.size() - 2];
                    CHECK(last.stage == MissionStage::Over && last.ended > last.began && !last.outcome.empty() &&
                          last.name != m.name);
                    CHECK(last.hits <= last.shots && last.surrendered <= last.detained && last.ended <= m.began);
                }
            }
            for (const auto& p : w.people)
                if (p.status == PersonStatus::Injured) wounded.insert(p.id);
            Json page;
            std::string error;
            if (w.now % 60 == 0)
                CHECK(parseJson(campaignJson(s), page, error) && page.find("operations") && page.find("services"));
            if (m.stage == MissionStage::Danger && all.size() == 3 &&
                !loaded) { // goes on alike from a save, in steps of any size
                loaded = w.now;
                Simulation t, u;
                const std::string half = s.save();
                CHECK(t.load(half).empty() && u.load(half).empty() && t.w.campaign.missions.size() == all.size());
                for (int n = 0; n < 60; ++n) t.advance(20);
                u.advance(1200);
                CHECK(t.stateHash() == u.stateHash());
            }
            if (all.size() == 9) break;
        }
        CHECK(w.campaign.missions.size() == 9);
        for (const Mission& m : w.campaign.missions) {
            if (m.stage != MissionStage::Over) continue;
            ++at(kinds, idx(m.kind)), at(dangerous, idx(m.kind)) += m.danger > 0;
            if (m.outcome == "the person is hurt" || m.outcome == "handed to the ambulance crew") CHECK(m.othersHurt > 0);
            held += m.detained, calm += m.surrendered, hurt += m.officersHurt + m.othersHurt, teams += m.specialists;
            indoors += m.operation != kNone && at(w.society.operations, m.operation).inside;
            if (m.agency != kNone) {
                std::lock_guard<std::mutex> guard(lock);
                leaders.insert(m.agency);
            }
        }
        if (seed == 1) { // the number and the commands are enough to see it all again
            Simulation again = city(seed, Profile::Action);
            again.advance((9 + static_cast<SimTime>(seed)) * kHour);
            for (const Command& c : w.commands) {
                again.advanceTo(c.t);
                CHECK(again.apply(c).empty());
            }
            again.advanceTo(w.now);
            CHECK(again.stateHash() == s.stateHash());
        }
    };
    std::vector<std::thread> all;
    for (uint64_t seed = 1; seed <= 6; ++seed) all.emplace_back(town, seed);
    for (auto& t : all) t.join();
    led = sizeOf(leaders);
    std::printf("operations: %d armed (%d with danger), %d groups (%d), %d arrests (%d) by %d services; %d held, %d gave up, "
                "%d hurt, %d still hurt later, %d teams, %d times indoors\n",
                kinds[0].load(), dangerous[0].load(), kinds[1].load(), dangerous[1].load(), kinds[2].load(), dangerous[2].load(),
                led.load(), held.load(), calm.load(), hurt.load(), stillHurt.load(), teams.load(), indoors.load());
    for (const auto& n : kinds) CHECK(n >= 8);                         // every kind of beginning
    CHECK(2 * dangerous[0] > kinds[0] && 2 * dangerous[1] > kinds[1]); // that can be watched
    CHECK(dangerous[2] > 0 && indoors > 0 && led > 1 && teams > 0);
    CHECK(held > 0 && calm > 0 && hurt > 0); // and every kind of end
}

/// Fights of Operations Mode, second by second: crews and teams of the city on one side, groups on the others.
void engagements() {
    std::array<std::atomic<int>, idx(MissionKind::Count)> kinds{};
    std::array<std::atomic<int>, 4> winners{};
    std::atomic<int> fights = 0, shots = 0, moved = 0, still = 0, teams = 0, hurt = 0, gaveUp = 0, away = 0, floors = 0,
                     close = 0, stuck = 0;
    std::atomic<long> seconds = 0;
    std::array<std::array<std::atomic<int>, 2>, 2> steps{}, gone{}; // outdoors and inside; the services and the others
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed, seed % 2 ? Profile::Action : Profile::HighIntensity);
        World& w = s.w;
        s.advance(10 * kHour);
        const auto say = [&](CommandType type, Id a, Id b = kNone, double x = 0) {
            Command c;
            c.type = type, c.a = a, c.b = b, c.x = x;
            return s.apply(c);
        };
        CHECK(!say(CommandType::OperationsOrder, 1).empty()); // the living city has no such commander
        CHECK(say(CommandType::BeginCampaign, kNone).empty());
        CHECK(!say(CommandType::OperationsSetting, 99).empty() && !say(CommandType::OperationsSetting, 1, kNone, 7).empty());
        const bool commands = seed == 4;
        if (commands) CHECK(say(CommandType::OperationsSetting, static_cast<Id>(CampaignSetting::Control), kNone, 1).empty());
        CHECK(say(CommandType::OperationsSetting, static_cast<Id>(CampaignSetting::Kind), kNone,
                  static_cast<double>(3 + static_cast<int>(seed % 3)))
                  .empty());
        std::map<int64_t, combat::Spot> before;
        std::map<int64_t, int> held; // seconds in which somebody walks and gets nowhere
        std::set<Id> ordered, pulled;
        SimTime loaded = 0;
        while (w.campaign.missions.size() < 5 && w.now < 3 * kDay) {
            const Engagement* e = std::as_const(s).engagementNow();
            if (!e || !e->fighting) {
                before.clear(), held.clear();
                s.advance(1);
                if (e = std::as_const(s).engagementNow(); commands && e && e->stage == EngagementStage::Planning &&
                                                          !ordered.count(e->id) &&
                                                          w.now > at(w.incidents, e->incident).reported + 5) {
                    ordered.insert(e->id);
                    CHECK(say(CommandType::OperationsRequest, static_cast<Id>(TeamKind::Response)).empty());
                    CHECK(e->stage == EngagementStage::Staging && e->units.size() == 1);
                    CHECK(!say(CommandType::OperationsDeploy, e->units[0], 0).empty()); // not twice
                    for (const TeamKind k : {TeamKind::Response, TeamKind::Medical, TeamKind::Patrol, TeamKind::Patrol})
                        say(CommandType::OperationsRequest, static_cast<Id>(k), k == TeamKind::Response);
                    CHECK(e->units.size() >= 3 && e->cost > 3000);
                    CHECK(!say(CommandType::OperationsDeploy, -5, 0).empty() && !say(CommandType::OperationsOrder, 9).empty());
                }
                continue;
            }
            ++seconds;
            const Id id = e->id;
            for (const auto& p : w.society.patients) // whoever waits for an ambulance is not at a police station
                if (p.civilian != kNone && p.stage != CareStage::Over)
                    CHECK(at(w.civilians, p.civilian).state == CivilianState::AwaitingCare);
            for (const auto& f : e->battle.fighters) before[f.key] = f.at;
            if (e->battle.first && !loaded && w.now - e->battle.first > 10) { // goes on alike from a save
                loaded = w.now;
                Simulation t, u;
                const std::string half = s.save();
                CHECK(t.load(half).empty() && u.load(half).empty());
                for (int n = 0; n < 40; ++n) t.advance(15);
                u.advance(600);
                CHECK(t.stateHash() == u.stateHash());
                const uint64_t untouched = s.stateHash(); // a player on foot cannot decide it by running people over
                for (const auto& f : e->battle.fighters)
                    CHECK(!say(CommandType::ReportInjury, static_cast<Id>(f.key), kNone, 0.9).empty());
                CHECK(s.stateHash() == untouched);
                const auto forces = forcesIn(s, battleKey(id));
                CHECK(forces.size() >= 2);
                Json page;
                std::string error;
                const std::string seen = entitiesJson(s, e->x, e->y, {});
                CHECK(parseJson(seen, page, error) && seen.find("\"posture\"") != std::string::npos);
                CHECK(parseJson(campaignJson(s), page, error) && page.find("engagement"));
            }
            if (commands && e->stage == EngagementStage::Fight && !pulled.count(id) && e->battle.first &&
                w.now - e->battle.first > 40) { // called back: they leave, and nobody shoots for them any more
                pulled.insert(id);
                CHECK(say(CommandType::OperationsOrder, static_cast<Id>(combat::Will::Withdraw)).empty());
            }
            s.advance(1);
            e = &at(w.campaign.engagements, id);
            for (const auto& f : e->battle.fighters) {
                const Id who = static_cast<Id>(f.key / 4);
                const Place& p = f.key % 4 == 2 ? at(w.people, who).body.at : at(w.civilians, who).body.at;
                if (e->fighting && f.able() && p.kind == PlaceKind::Point)
                    CHECK(std::hypot(p.x - f.at.x, p.y - f.at.y) < 0.01); // the fight and the city agree
                const auto was = before.find(f.key);
                if (was == before.end() || !f.able()) continue;
                const double went = std::hypot(f.at.x - was->second.x, f.at.y - was->second.y);
                if (was->second.building == f.at.building) CHECK(went < 6); // nobody jumps
                if (e->battle.last && w.now - e->battle.last < 15) // while they shoot; before and after that people may wait
                    ++(went > 0.3 ? moved : still), ++at(steps[f.at.building != kNone], f.side == 0 ? 0 : 1),
                        at(gone[f.at.building != kNone], f.side == 0 ? 0 : 1) += went > 0.3;
                floors += f.at.floor != was->second.floor;
                const bool goes = f.activity == combat::Activity::Walking || f.activity == combat::Activity::Running;
                int& waits = held[f.key];
                waits = goes && went < 0.1 && f.at.floor == was->second.floor ? waits + 1 : 0;
                stuck += waits >= 5; // every second after the fifth
                if (f.at.building == kNone) CHECK(s.houseAt(f.at.x, f.at.y) == kNone || went < 6);
                for (const auto& g : e->battle.fighters)
                    close += &g > &f && g.able() && g.at.building == f.at.building && g.at.floor == f.at.floor &&
                             std::hypot(g.at.x - f.at.x, g.at.y - f.at.y) < 0.4;
            }
            if (e->fighting) continue;
            ++fights, shots += [&] {
                int n = 0;
                for (const auto& f : e->battle.fighters) n += f.shots;
                return n;
            }();
            ++at(kinds, idx(w.campaign.missions.back().kind)), ++at(winners, e->battle.winner + 1);
            CHECK(!e->battle.outcome.empty());
            for (const auto& q : e->battle.squads) teams += q.side == 0 && q.kind != "patrol";
            for (const auto& f : e->battle.fighters) {
                hurt += f.activity == combat::Activity::Down, gaveUp += f.activity == combat::Activity::Surrendered;
                away += f.activity == combat::Activity::Gone;
                if (f.activity == combat::Activity::Down && f.key % 4 == 2) // it lasts
                    CHECK(at(w.people, static_cast<Id>(f.key / 4)).status != PersonStatus::Active);
            }
        }
        CHECK(w.campaign.missions.size() == 5 && w.campaign.spent > 0);
    };
    std::vector<std::thread> all;
    for (uint64_t seed = 1; seed <= 6; ++seed) all.emplace_back(town, seed);
    for (auto& t : all) t.join();
    std::printf("engagements: %d fights (%d %d %d) in %ld seconds, %d shots, %d hurt, %d gave up, %d got away, %d teams; won by "
                "nobody %d, services %d, groups %d %d; %d steps, %d still, %d floors, %d too close, %d stuck\n",
                fights.load(), kinds[3].load(), kinds[4].load(), kinds[5].load(), seconds.load(), shots.load(), hurt.load(),
                gaveUp.load(), away.load(), teams.load(), winners[0].load(), winners[1].load(), winners[2].load(),
                winners[3].load(), moved.load(), still.load(), floors.load(), close.load(), stuck.load());
    for (size_t i = 0; i < 2; ++i)
        std::printf("  %s: services take a step in %d of %d seconds, groups in %d of %d\n", i ? "inside" : "outdoors",
                    gone[i][0].load(), steps[i][0].load(), gone[i][1].load(), steps[i][1].load());
    CHECK(fights >= 18 && kinds[3] > 3 && kinds[4] > 3 && kinds[5] > 3);
    CHECK(shots > 30 * fights && teams >= 2 * fights && hurt > fights && gaveUp > 0 && away > 0);
    CHECK(winners[1] > 0 && winners[2] + winners[3] > 0);
    CHECK(4 * moved > still); // they do not stand and shoot
    CHECK(close * 200 < moved + still && stuck * 200 < moved + still);
}

/// Cities that are left alone: nobody is armed, angered or sent by the test. Teams are there at every hour, some of them before
/// there is anybody to talk to, and groups that meet do what their leaders want.
void natural() {
    std::array<std::atomic<int>, 4> hours{}, ready{};
    std::array<std::atomic<int>, 5> aims{};
    std::atomic<int> meetings = 0, fought = 0, early = 0, standoffs = 0;
    std::atomic<bool> saved = false;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed, seed % 2 ? Profile::HighIntensity : Profile::Action);
        World& w = s.w;
        std::set<Id> met, open;
        SimTime hour = 8 * kHour;
        while (w.now < 8 * kDay) {
            bool busy = false;
            for (const auto& c : w.society.clashes) {
                CHECK(c.aim[0] >= 0 && c.aim[0] < 5 && c.aim[1] >= 0 && c.aim[1] < 5);
                if (c.stage != ClashStage::Facing && c.stage != ClashStage::Open) continue;
                busy = true;
                if (met.insert(c.id).second) ++meetings;
                if (c.stage == ClashStage::Open && open.insert(c.id).second) ++fought;
                for (int a : c.aim) ++aims[static_cast<size_t>(a)];
                const auto forces = forcesIn(s, clashKey(c.id));
                CHECK(forces.size() >= 2 && forces[0].side == 1 && forces[1].side == 2);
                int all = 0;
                for (const Force& f : forces)
                    if (f.kind == ForceKind::Group) all += f.strength + f.hurt + f.left;
                CHECK(all == sizeOf(c.fighters));
                Json page; // what the observer gets while they are at it
                std::string error;
                const std::string seen = entitiesJson(s, c.x, c.y, {});
                CHECK(parseJson(seen, page, error) && seen.find("\"kind\":\"group\"") != std::string::npos);
                if (c.aim[0] && !saved.exchange(true)) { // they still want the same after loading
                    Simulation t, u;
                    const std::string half = s.save();
                    CHECK(t.load(half).empty() && u.load(half).empty() && at(t.w.society.clashes, c.id).aim == c.aim);
                    for (int n = 0; n < 30; ++n) t.advance(10);
                    u.advance(300);
                    CHECK(t.stateHash() == u.stateHash());
                }
            }
            for (const auto& k : w.society.contacts) {
                if (k.stage != ContactStage::Standoff) continue;
                const auto forces = forcesIn(s, k.id);
                CHECK(forces.size() > 1 && forces[0].kind == ForceKind::Person);
                for (const Force& f : forces) CHECK(!f.name.empty() && !f.doing.empty() && f.strength + f.hurt + f.left > 0);
            }
            CHECK(forcesIn(s, sizeOf(w.society.contacts)).empty() && forcesIn(s, kNone).empty());
            s.advance(busy ? 5 : 60);
            if (w.now < hour) continue;
            hour += kHour;
            std::array<bool, 4> there{};
            for (const auto& u : w.units)
                if (const int k = u.status == UnitStatus::OffDuty ? -1 : s.specialistOf(u); k >= 0)
                    there[static_cast<size_t>(k)] = true;
            for (size_t k = 0; k < 4; ++k) ++hours[k], ready[k] += there[k];
        }
        for (const auto& x : w.society.supports) early += x.arrived > 0 && x.by == kNone;
        standoffs += w.society.stats.standoffs;
    };
    std::vector<std::thread> all;
    for (uint64_t seed = 1; seed <= 4; ++seed) all.emplace_back(town, seed);
    for (auto& a : all) a.join();
    for (size_t k = 0; k < 4; ++k) {
        std::printf("  %s: on duty in %d of %d hours\n", kSpecialismNames[k], ready[k].load(), hours[k].load());
        CHECK(ready[k] > 0.8 * hours[k]);
    }
    std::printf("  %d standoffs, %d meetings of groups, %d of them fights; %d teams came without being asked for by officers\n",
                standoffs.load(), meetings.load(), fought.load(), early.load());
    CHECK(standoffs > 10 && early > 3 && fought > 0 && fought < meetings); // not every meeting ends in a fight
    CHECK(aims[static_cast<size_t>(ClashAim::Hold)] + aims[static_cast<size_t>(ClashAim::Talk)] > 0 &&
          aims[static_cast<size_t>(ClashAim::Press)] > 0);
}
} // namespace

/// Planned arrests: they follow from a case, need an authorisation, take crews that exist, and end in many ways.
void operation() {
    std::map<OpResult, int> results;
    int delays = 0, saved = 0, searched = 0;
    std::mutex sums;
    const auto months = [&](uint64_t seed) {
        Simulation s = city(seed);
        const World& w = s.w;
        std::set<Id> met;
        std::set<OpStage> kept;
        std::map<OpResult, int> own;
        while (w.now < 16 * kDay) {
            const bool near = std::any_of(w.society.operations.begin(), w.society.operations.end(), [](const Operation& o) {
                return o.stage == OpStage::Encounter || o.stage == OpStage::Travel || o.stage == OpStage::Searching;
            });
            s.advance(near ? 5 : 10 * kMinute);
            for (const auto& o : w.society.operations) {
                if (o.stage != OpStage::Encounter) continue;
                met.insert(o.id);
                const Incident& i = at(w.incidents, o.incident);
                CHECK(i.arrived > 0 && i.closed == 0 && o.granted > 0);
                CHECK(o.contact != kNone || !i.units.empty()); // afterwards the crew may be on its way with the person
                if (kept.insert(o.stage).second) {             // a save at the door
                    Simulation t, u;
                    CHECK(t.load(s.save()).empty() && u.load(s.save()).empty());
                    for (int n = 0; n < 900; ++n) t.advance(4);
                    u.advance(3600);
                    CHECK(t.stateHash() == u.stateHash());
                }
            }
        }
        const std::string view = stateJson(s);
        CHECK(view.find("\"operations\":[") != std::string::npos && view.find("overstated") == std::string::npos);
        int put = 0, search = 0;
        for (const auto& o : w.society.operations) {
            const Case& f = at(w.society.cases, o.file);
            CHECK(f.agency == o.agency || f.partner != kNone || o.stage == OpStage::Over);
            CHECK(o.asked > 0 && !o.notes.empty() && at(w.agencies, o.agency).can[idx(Capability::Patrol)]);
            if (o.granted) CHECK(o.commander != kNone && at(w.people, o.commander).agency == o.agency && o.planned > o.granted);
            if (o.incident != kNone) CHECK(o.granted > 0 && o.granted < at(w.incidents, o.incident).created && !o.units.empty());
            if (o.stage == OpStage::Over) {
                ++own[o.result];
                CHECK(o.closed >= o.asked && o.closed - o.asked < 8 * kDay);
                CHECK(o.incident != kNone || o.result == OpResult::Cancelled || o.result == OpResult::Refused);
            }
            if (o.wrongAddress && o.stage == OpStage::Over && o.incident != kNone)
                CHECK(o.result == OpResult::WrongAddress || o.result == OpResult::NobodyThere || o.result == OpResult::BrokenOff);
            put += o.delays, search += o.found;
        }
        for (const auto& u : w.units) // nobody waits at a briefing for ever
            CHECK(u.status == UnitStatus::OffDuty || u.duty != Duty::Briefing || w.now - u.dutySince < 3 * kHour);
        const std::lock_guard<std::mutex> hold(sums);
        for (const auto& [r, n] : own) results[r] += n;
        delays += put, searched += search, saved += sizeOf(kept);
    };
    std::vector<std::thread> towns;
    for (const uint64_t seed : {2, 3, 4}) towns.emplace_back(months, seed);
    months(1);
    for (auto& t : towns) t.join();
    int all = 0;
    for (const auto& [r, n] : results) std::printf("  %s: %d\n", nameOf(kOpResultNames, r), n), all += n;
    std::printf("  %d postponements, evidence found %d times, saved at the door in %d towns\n", delays, searched, saved);
    CHECK(all > 20 && results.size() >= 4 && saved == 4 && searched > 0 && delays > 0);
    CHECK(results[OpResult::Arrested] + results[OpResult::Surrendered] < all); // they do not always succeed

    // What the law says decides: a magistrate who wants more than there is refuses, and an old authorisation is void.
    const auto under = [&](const char* rule, double value) {
        Simulation s = city(2);
        for (auto& act : s.w.scenario.legislation)
            for (auto& x : act.sections)
                if (x.rule == rule) x.value = value;
        s.advance(8 * kDay);
        std::map<OpResult, int> n;
        for (const auto& o : s.w.society.operations)
            if (o.stage == OpStage::Over) ++n[o.result];
        return n;
    };
    const auto strict = under("arrest_evidence", 1.5), brief = under("authorisation_days", 0.02);
    CHECK(strict.size() == 1 && strict.count(OpResult::Refused));
    CHECK(brief.size() == 1 && brief.count(OpResult::Cancelled));
}

/// Somebody who can hurt officers from far away: people take cover, one officer leads, and it ends in one way or another.
void tactics() {

    std::atomic<int> set = 0, attacks = 0, hidden = 0, led = 0, over = 0, sheltered = 0, apart = 0, known = 0;
    std::map<std::string, int> ends;
    std::mutex sums;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        for (auto& p : w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4;
        std::set<Id> changed;
        size_t old = 0;
        bool saved = false;
        s.advance(8 * kDay); // investigations take their time
        while (w.now < 17 * kDay) {
            auto& all = w.society.contacts;
            while (old < all.size() && all[old].stage == ContactStage::Over) ++old;
            bool busy = false;
            for (size_t i = old; i < all.size(); ++i) busy |= all[i].stage == ContactStage::Standoff;
            const int before = w.society.stats.distant;
            const SimTime was = w.now;
            std::set<std::pair<Id, Id>> present; // whoever comes in the same second has yet to hear of it
            for (size_t i = old; i < all.size(); ++i)
                for (const auto& v : all[i].views) present.insert({all[i].id, v.officer});
            s.advance(busy ? 1 : 30);
            const auto fired = [&](Id contact) { // there can be two such encounters at the same time
                return std::any_of(w.society.moments.begin(), w.society.moments.end(), [&](const Moment& m) {
                    return m.t > was && m.contact == contact && m.kind == MomentKind::Attack && m.tool == "distant";
                });
            };
            attacks += w.society.stats.distant - before;
            for (size_t i = old; i < all.size(); ++i) {
                PoliceContact& k = all[i];
                if (k.stage != ContactStage::Standoff) continue;
                if (changed.insert(k.id).second) { // the worst case
                    k.carries = Carries::Weapon, k.distant = k.shown = true, k.tries = 3;
                    k.nerve = 0.97, k.stance = Stance::Menacing;
                    ++set;
                    continue;
                }
                if (w.now - k.since < 600 && fired(k.id))
                    for (const auto& v : k.views) {
                        if (!present.count({k.id, v.officer})) continue;
                        ++known;
                        CHECK(v.hurt || k.tries == 3 || v.armed > 0.5); // they all know now
                    }
                hidden += k.hiding, led += k.coordinator != kNone;
                for (const auto& v : k.views) sheltered += v.sheltered;
                CHECK(k.coordinator == kNone ||
                      std::any_of(k.views.begin(), k.views.end(),
                                  [&](const Impression& v) { return v.officer == k.coordinator && !v.hurt; }) ||
                      std::any_of(k.views.begin(), k.views.end(), [](const Impression& v) { return v.hurt; }));
                for (const auto& v : k.views) // following is not obeying: some decide otherwise
                    apart += k.coordinator != kNone && v.danger > 0.6 && v.response != Response::Shelter;
                if (!saved && k.coordinator != kNone && k.tries < 3) {
                    saved = true;
                    Simulation t, u;
                    CHECK(t.load(s.save()).empty() && u.load(s.save()).empty());
                    for (int n = 0; n < 1200; ++n) t.advance(1);
                    u.advance(1200);
                    CHECK(t.stateHash() == u.stateHash());
                }
            }
        }
        s.advance(2 * kHour);
        const std::lock_guard<std::mutex> hold(sums);
        for (const auto& k : w.society.contacts)
            if (changed.count(k.id) && k.started < 9 * kDay) {
                CHECK(k.stage == ContactStage::Over || k.stage == ContactStage::Transport || k.stage == ContactStage::Aid);
                over += k.stage == ContactStage::Over;
            }
        for (const auto& k : w.society.contacts)
            if (changed.count(k.id) && k.stage == ContactStage::Over) ++ends[k.outcome];
    };
    std::atomic<uint64_t> next = 1;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 24;) town(seed);
        });
    for (auto& x : all) x.join();
    for (const auto& [what, n] : ends) std::printf("  %s: %d\n", what.c_str(), n);
    std::printf(
        "  %d dangerous people, %d attacks from a distance, %d s in hiding, %d s led by one officer, %d officer seconds behind "
        "cover, %d against advice\n",
        set.load(), attacks.load(), hidden.load(), led.load(), sheltered.load(), apart.load());
    CHECK(set > 15 && attacks > 10 && hidden > 0 && led > 0 && sheltered > 0 && apart > 0 && known > 10);
    CHECK(ends.size() >= 3); // not always the same end
}

/// Weapons are objects with rounds in them: nothing is fired that was not drawn and loaded, every round goes somewhere, it stops
/// when the danger is over, and every use by an officer is looked into.
void firearms() {
    std::atomic<int> rounds = 0, byOthers = 0, empty = 0, reloads = 0, wide = 0, away = 0, reviewed = 0;
    std::atomic<bool> saved = false;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        for (auto& p : w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4;
        std::set<Id> set;
        std::map<int64_t, Firearm> before;
        while (w.now < 8 * kDay) {
            bool busy = false;
            for (auto& k : w.society.contacts) {
                busy |= k.stage != ContactStage::Over && k.stage != ContactStage::Transport; // a standoff can begin at any second
                if (k.stage != ContactStage::Standoff) continue;
                if (!set.insert(k.id).second) continue;
                k.carries = Carries::Weapon, k.distant = k.shown = true, k.nerve = 0.97, k.stance = Stance::Menacing,
                k.tries = 12;
                Firearm& f = s.firearm(4 * int64_t{k.civilian} + 1, kNone);
                f.loaded = 1, f.spare = k.id % 2 ? 5 : 0;
            }
            for (const auto& u : w.units) // and a crew that has arrived can be in one within seconds
                busy |= u.status == UnitStatus::OnScene && at(w.agencies, u.agency).can[idx(Capability::Patrol)];
            before.clear();
            for (const auto& f : w.society.firearms) before[f.who] = f;
            std::map<Id, ContactStage> stages;
            for (const auto& k : w.society.contacts) stages[k.id] = k.stage;
            std::map<int64_t, Point2> stood; // shots of a second are fired before anybody takes a step in it
            for (const auto& k : w.society.contacts) {
                if (k.stage != ContactStage::Standoff) continue;
                double x, y, h;
                s.bodyPosition(at(w.civilians, k.civilian).body, x, y, h);
                stood[4 * int64_t{k.civilian} + 1] = {x, y};
                for (const auto& v : k.views)
                    s.bodyPosition(at(w.people, v.officer).body, x, y, h), stood[4 * int64_t{v.officer} + 2] = {x, y};
            }
            const SimTime was = w.now;
            s.advance(busy ? 1 : 30);
            for (const auto& d : w.society.discharges) {
                if (d.t <= was) continue;
                ++rounds, byOthers += d.who % 4 == 1;
                CHECK(before.count(d.who) && before[d.who].drawn && before[d.who].loaded > 0 && before[d.who].ready <= d.t);
                CHECK(d.left == before[d.who].loaded - 1);
                CHECK(d.contact < 0 || stages[d.contact] == ContactStage::Standoff); // not after somebody has given up
                CHECK(d.hit || std::hypot(d.tx - d.x, d.ty - d.y) > 1);
                if (d.contact >= 0 && at(w.society.contacts, d.contact).building == kNone) { // nobody shoots through a house
                    double x, y, h;
                    const Id them = static_cast<Id>(d.target / 4);
                    s.bodyPosition(d.target % 4 == 2 ? at(w.people, them).body : at(w.civilians, them).body, x, y, h);
                    const auto then = stood.find(d.target); // whoever is shot at may be behind a corner a second later
                    CHECK(s.inSight(d.x, d.y, x, y) ||
                          (busy && then != stood.end() && s.inSight(d.x, d.y, then->second.x, then->second.y)));
                }
                wide += !d.hit;
            }
            for (const auto& f : w.society.firearms) {
                CHECK(f.loaded >= 0 && f.spare >= 0);
                empty += f.drawn && f.loaded + f.spare == 0;
                if (before.count(f.who) && before[f.who].drawn && !f.drawn) ++away;
            }
            for (const auto& m : w.society.moments) reloads += m.t > was && m.kind == MomentKind::Reload;
            if (busy && !w.society.discharges.empty() && w.society.discharges.back().t == w.now && !saved.exchange(true)) {
                Simulation t, u;
                const std::string half = s.save();
                CHECK(t.load(half).empty() && u.load(half).empty());
                for (int n = 0; n < 900; ++n) t.advance(1);
                u.advance(900);
                CHECK(t.stateHash() == u.stateHash());
            }
        }
        for (const auto& d : w.society.discharges)
            if (d.who % 4 == 2 && d.contact >= 0 &&
                w.society.contacts[static_cast<size_t>(d.contact)].stage == ContactStage::Over) {
                CHECK(d.inquiry != kNone &&
                      w.society.inquiries[static_cast<size_t>(d.inquiry)].officer == static_cast<Id>(d.who / 4));
                ++reviewed;
            }
    };
    std::atomic<uint64_t> next = 1;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 14;) town(seed);
        });
    for (auto& a : all) a.join();
    std::printf("  %d rounds, %d by residents, %d went wide, %d reloads, %d s with an empty weapon, %d put away, %d reviewed\n",
                rounds.load(), byOthers.load(), wide.load(), reloads.load(), empty.load(), away.load(), reviewed.load());
    CHECK(rounds > 20 && byOthers > 5 && rounds > byOthers && wide > 5 && reloads > 0 && away > 5 && reviewed > 5 && saved);
}

/// People on foot get where they want to go, through yards and along streets, and never turn round on the way.
void onfoot() {
    const Simulation s = city(3);
    Rng r{616};
    int asked = 0, arrived = 0, far = 0;
    double most = 0;
    for (int tries = 0; asked < 160 && tries < 4000; ++tries) {
        const Building& b = at(s.w.buildings, r.index(sizeOf(s.w.buildings)));
        combat::Spot me, to;
        me.x = b.x + r.range(-50, 50), me.y = b.y + r.range(-50, 50);
        const double way = r.range(0, 6.2831853), away = r.range(30, 650);
        to.x = me.x + away * std::cos(way), to.y = me.y + away * std::sin(way);
        bool town = false; // a goal beside a house, not out in the fields
        for (const auto& k : s.w.buildings) town |= std::hypot(k.x - to.x, k.y - to.y) < 60;
        if (!town || !s.outside(me.x, me.y) || !s.outside(to.x, to.y) || s.inSight(me.x, me.y, to.x, to.y)) continue;
        ++asked, far += away > 300;
        BattleGround ground(s, me.x, me.y, 1);
        double walked = 0;
        bool there = false;
        for (int n = 0; !there && n < 1500; ++n) {
            const combat::Spot was = me;
            ground.move(0, me, to, 1.5);
            const double went = std::hypot(me.x - was.x, me.y - was.y);
            CHECK(went < 1.6 && s.outside(me.x, me.y));
            walked += went;
            there = std::hypot(me.x - to.x, me.y - to.y) < 1;
        }
        arrived += there;
        if (there) most = std::max(most, walked / away);
    }
    std::printf("onfoot: %d of %d arrived, %d from far away, at most %.1f times the distance\n", arrived, asked, far, most);
    CHECK(asked == 160 && far > 40 && 100 * arrived >= 98 * asked);
}

/// What is recorded for looking at again: it does not touch the city, holds what happened, and never grows beyond its limit.
void replay() {
    std::atomic<int> shown = 0, kept = 0;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed), plain = city(seed);
        for (Simulation* x : {&s, &plain}) {
            for (auto& p : x->w.society.people)
                p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4, p.anger = std::max(p.anger, 0.5);
            for (auto& n : x->w.regional.networks) n.arms = std::max(n.arms, 3);
        }
        Recorder r;
        for (int i = 0; i < 6 * 48; ++i) r.advance(s, 1800); // as the fastest speed does
        for (int i = 0; i < 6; ++i) plain.advance(kDay);
        CHECK(s.stateHash() == plain.stateHash());
        CHECK(r.all().size() <= Recorder::kReplays && r.bytes() <= Recorder::kBytes);
        kept += static_cast<int>(r.all().size());
        for (const auto& x : r.all()) {
            CHECK(!x.frames.empty() && x.frames.size() <= Recorder::kFrames && x.to >= x.from);
            const bool leaving = x.about >= 0 && s.w.society.contacts[static_cast<size_t>(x.about)].stage != ContactStage::Over;
            CHECK(!x.closed || !x.outcome.empty() || leaving || x.frames.size() == Recorder::kFrames);
            for (const auto& m : s.w.society.moments)
                if (m.contact == x.about && (m.kind == MomentKind::Attack || m.kind == MomentKind::Force)) {
                    const std::string key = "\"key\":" + std::to_string(m.who);
                    shown += std::any_of(x.frames.begin(), x.frames.end(),
                                         [&](const std::string& f) { return f.find(key) != std::string::npos; });
                }
            size_t from = 0, parts = 0;
            for (std::string part; parts < 100; ++parts) {
                part = r.framesJson(x.id, from);
                const size_t next = std::stoul(part.substr(part.rfind(':') + 1));
                if (next == from) break;
                from = next;
            }
            CHECK(from == x.frames.size());
        }
        std::printf("  %zu recordings, %.1f MiB\n", r.all().size(), static_cast<double>(r.bytes()) / 1048576);
        r.clear();
        CHECK(r.bytes() == 0 && r.listJson() == "[]");
    };
    std::vector<std::thread> others;
    for (uint64_t seed = 76; seed <= 78; ++seed) others.emplace_back(town, seed);
    town(75);
    for (auto& o : others) o.join();
    CHECK(kept > 4 && shown > 10); // what happened can be seen again
}

/// Groups quarrel, fight, tire and make peace over days, with the same people, while the city goes on.
void factions() {
    std::atomic<int> feuds = 0, clashes = 0, hurt = 0, notes = 0, police = 0, calm = 0, hostile = 0, dead = 0, moved = 0;
    std::set<std::string> ends;
    std::mutex sums;
    std::atomic<bool> saved = false;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        for (auto& p : w.society.people) p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4, p.anger = std::max(p.anger, 0.5);
        if (seed % 2)
            for (auto& n : w.regional.networks) n.arms = std::max(n.arms, 3);
        size_t moment = 0;
        std::vector<Id> homes;
        for (const auto& c : w.civilians) homes.push_back(c.home);
        SimTime stirred = kDay;
        std::array<std::ptrdiff_t, 24> quietest; // by hour: the fewest on their way while no fight was on, the first day included
        quietest.fill(1000000);
        while (w.now < 9 * kDay) {
            if (seed % 2 && w.now >= stirred) { // in every other town the groups are out for a fight, day after day
                stirred += kDay;
                for (auto& f : w.society.feuds)
                    if (f.clash == kNone && f.stage != FeudStage::Truce)
                        f.stage = FeudStage::Open, f.relation = std::min(f.relation, -0.8);
                for (auto& n : w.regional.networks) n.morale = std::max(n.morale, 0.7);
            }
            const Clash* on = nullptr;
            for (const auto& c : w.society.clashes)
                if (c.stage != ClashStage::Over) on = &c;
            const SimTime was = w.now;
            const bool close = on && on->stage != ClashStage::Gathering;
            std::set<int64_t> able;
            if (close)
                for (const auto& c : w.society.clashes)
                    for (const auto& f : c.fighters)
                        if (s.fights(f)) able.insert(4 * int64_t{f.civilian} + 1);
            const Id id = on ? on->id : kNone;
            s.advance(close ? 1 : on ? 10 : 60);
            const auto moving = std::count_if(w.movers.begin(), w.movers.end(), [](const Mover& m) { return m.active; });
            const auto hour = static_cast<size_t>(w.now % kDay / kHour);
            if (!close) {
                quietest[hour] = std::min(quietest[hour], moving);
                continue;
            }
            const Clash& c = w.society.clashes[static_cast<size_t>(id)];
            for (const auto& m : w.society.moments)
                if (m.t > was && m.contact == clashKey(id) && m.kind == MomentKind::Attack) {
                    const auto fit = [&](int64_t who) { // before that second, or since a crew let go of them in it
                        return able.count(who) || std::any_of(c.fighters.begin(), c.fighters.end(), [&](const Fighter& f) {
                                   return 4 * int64_t{f.civilian} + 1 == who && s.fights(f);
                               });
                    };
                    CHECK(fit(m.who) && fit(m.target)); // neither those who lie there nor those who left
                    ++moment;
                }
            // Everybody else has other things to do. By day that is a crowd; at night it is as many as at that hour without a
            // fight.
            CHECK(moving > 20 || ((hour < 7 || hour >= 20) && 2 * moving >= quietest[hour]));
            if (c.stage == ClashStage::Open && !saved.exchange(true)) {
                Simulation t, u;
                const std::string half = s.save();
                CHECK(t.load(half).empty() && u.load(half).empty());
                for (int n = 0; n < 1800; ++n) t.advance(1);
                u.advance(1800);
                CHECK(t.stateHash() == u.stateHash());
            }
        }
        const auto& y = w.society;
        const std::lock_guard<std::mutex> hold(sums);
        for (const auto& c : y.clashes) {
            if (c.stage != ClashStage::Over) continue;
            ends.insert(c.outcome), police += c.police > 0;
            int down = 0;
            for (const auto& f : c.fighters) {
                CHECK(w.regional.networks.size() > static_cast<size_t>(y.feuds[static_cast<size_t>(c.feud)].b));
                if (!f.down) continue;
                ++down;
                CHECK(std::any_of(y.patients.begin(), y.patients.end(),
                                  [&](const Patient& p) { return p.civilian == f.civilian; }));
                CHECK(std::any_of(y.offences.begin(), y.offences.end(),
                                  [&](const Offence& o) { return o.kind == OffenceKind::Assault && o.victim == f.civilian; }));
            }
            CHECK(down == c.hurtA + c.hurtB);
            hurt += down, ++clashes;
        }
        for (const auto& f : y.feuds) {
            feuds += f.stage == FeudStage::Open || f.clashes > 0, notes += static_cast<int>(f.notes.size());
            (f.relation > 0 ? calm : hostile) += 1;
            CHECK(f.relation >= -1 && f.relation <= 1 && f.notes.size() <= 24);
        }
        for (const auto& n : w.regional.networks) {
            dead += n.dead;
            CHECK(n.morale >= 0 && n.morale <= 1 && n.fatigue >= 0 && n.fatigue <= 1);
            CHECK(n.members.empty() || n.leader == kNone || std::count(n.members.begin(), n.members.end(), n.leader) <= 1);
        }
        int elsewhere = 0;
        for (const auto& c : w.civilians) {
            const Id before = homes[static_cast<size_t>(c.id)];
            if (c.home == before) continue;
            ++elsewhere;
            CHECK(w.buildings[static_cast<size_t>(c.home)].district != w.buildings[static_cast<size_t>(before)].district);
        }
        CHECK(elsewhere <= y.stats.movedAway && elsewhere < 150 &&
              (elsewhere == 0 || !y.discharges.empty() || !y.clashes.empty()));
        moved += elsewhere;
        // Whoever dies leaves the group, and it does not forget.
        CrimeNetwork& n = w.regional.networks[0];
        const size_t many = n.members.size();
        const double morale = n.morale;
        const Id gone = n.members[0];
        s.memberLost(gone);
        CHECK(n.members.size() == many - 1 && n.morale < morale && w.society.people[static_cast<size_t>(gone)].network == kNone);
    };
    std::atomic<uint64_t> next = 82;
    std::vector<std::thread> all;
    for (int n = 0; n < 4; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 89;) town(seed);
        });
    for (auto& a : all) a.join();
    std::printf("  %d conflicts, %d pairs on good terms and %d not, %d fights, %d hurt, police there in %d, %d dead, %d notes, "
                "%d residents moved away\n",
                feuds.load(), calm.load(), hostile.load(), clashes.load(), hurt.load(), police.load(), dead.load(), notes.load(),
                moved.load());
    for (const auto& e : ends) std::printf("    %s\n", e.c_str());
    CHECK(feuds > 3 && calm > 10 && hostile > 10 && clashes > 4 && hurt > 3 && police > 1 && moved > 0 && ends.size() >= 2 &&
          saved);
}

/// Every building has rooms that fit, and the people in stations are in the rooms where their duty takes them.
void interior() {
    Simulation s = city(5);
    const World& w = s.w;
    int rooms = 0;
    for (const auto& b : w.buildings) {
        const Interior& plan = s.interior(b.id);
        CHECK(std::abs(plan.length * plan.depth - b.width * b.depth) < 0.01 && plan.floors == std::max(1, b.floors));
        double x, y;
        plan.toWorld(plan.entry, 0, x, y);
        CHECK(std::hypot(x - b.doorX, y - b.doorY) < std::max(3.0, 0.3 * plan.length)); // the door is where the street is
        for (size_t i = 0; i < plan.rooms.size(); ++i) {
            const Room& r = plan.rooms[i];
            ++rooms;
            CHECK(r.p0 >= 0 && r.q0 >= 0 && r.p1 <= plan.length && r.q1 <= plan.depth && r.p1 - r.p0 > 2.5 && r.q1 - r.q0 > 2.5);
            CHECK(r.floor < plan.floors && r.doorP > r.p0 && r.doorP < r.p1);
            CHECK(std::abs(std::abs(r.doorQ - r.aisle) - kAisleWidth / 2) < 1e-9 &&
                  std::count(plan.aisles.begin(), plan.aisles.end(), r.aisle));
            CHECK(r.p1 - r.p0 < 10 && r.q1 - r.q0 < 10.5);
            for (const auto& k : r.spots) CHECK(k.p > r.p0 && k.p < r.p1 && k.q > r.q0 && k.q < r.q1);
            for (size_t j = i + 1; j < plan.rooms.size() && plan.rooms[j].floor == r.floor; ++j) {
                const Room& o = plan.rooms[j];
                CHECK(o.p0 >= r.p1 - 1e-9 || o.p1 <= r.p0 + 1e-9 || o.q0 >= r.q1 - 1e-9 || o.q1 <= r.q0 + 1e-9);
            }
        }
        if (b.kind == BuildingKind::PoliceStation || b.kind == BuildingKind::PoliceHeadquarters)
            for (const RoomKind k : {RoomKind::Briefing, RoomKind::Equipment, RoomKind::Office, RoomKind::Investigation,
                                     RoomKind::Dispatch, RoomKind::Garage, RoomKind::Staff, RoomKind::Custody})
                CHECK(plan.find(k, 0) >= 0);
    }
    // Two days: where they are follows from what they do, they walk there, and nobody jumps.
    s.advance(4 * kHour);
    std::map<int64_t, std::set<RoomKind>> visited;
    std::map<int64_t, std::pair<Id, IndoorSpot>> last;
    std::set<Id> cells;
    int jumps = 0, wrong = 0, together = 0, walking = 0, seen = 0;
    std::string half;
    // Two days, and on until somebody has been held in the cells.
    for (SimTime t = 0; t < 44 * kHour || (cells.empty() && t < 12 * kDay); ++t) {
        const bool close = t < 5 * kHour; // around a change of shift second by second
        s.advance(close ? 1 : 60);
        if (!close) t += 59;
        if (half.empty() && t > 2 * kHour) half = s.save();
        std::map<int64_t, std::pair<Id, IndoorSpot>> now;
        std::map<std::array<int, 3>, int> used;
        for (const auto& k : w.society.stays) {
            const Interior& plan = s.interior(k.building);
            const IndoorSpot at_ = indoorAt(plan, k, w.now);
            now[k.who] = {k.building, at_};
            ++seen, walking += at_.moving;
            CHECK(at_.floor >= 0 && at_.floor < plan.floors && at_.p >= 0 && at_.p <= plan.length && at_.q >= 0 &&
                  at_.q <= plan.depth);
            const RoomKind kind = plan.rooms[static_cast<size_t>(k.room)].kind;
            visited[k.who].insert(kind);
            if (k.spot >= 0) together += ++used[{k.building, k.room, k.spot}] > 1;
            if (const auto l = last.find(k.who);
                close && l != last.end() && l->second.first == k.building && l->second.second.floor == at_.floor)
                jumps += std::hypot(at_.p - l->second.second.p, at_.q - l->second.second.q) > 1.35;
            const Id id = static_cast<Id>(k.who / 4);
            if (k.who % 4 == 1) {
                const bool held = at(w.civilians, id).state == CivilianState::Custody;
                if (held) cells.insert(id);
                continue;
            }
            const Person& p = at(w.people, id);
            if (p.unit == kNone || !p.onDuty || at_.moving) continue;
            const Unit& u = at(w.units, p.unit);
            if (w.now - u.dutySince < 2 * kMinute || u.status != UnitStatus::Station || p.body.at.kind != PlaceKind::Building)
                continue;
            wrong += (u.duty == Duty::Briefing && kind != RoomKind::Briefing && plan.find(RoomKind::Briefing, 0) >= 0) ||
                     (u.duty == Duty::Break && kind != RoomKind::Staff && plan.find(RoomKind::Staff, 0) >= 0);
        }
        last = std::move(now);
    }
    int shift = 0;
    for (const auto& [who, kinds] : visited)
        shift +=
            who % 4 == 2 && kinds.count(RoomKind::Briefing) && kinds.count(RoomKind::Equipment) && kinds.count(RoomKind::Garage);
    std::printf("  %d rooms; %zu people followed, %d went through briefing, equipment room and garage, %zu in cells, %d jumps, "
                "%d in the wrong room, %.1f %% walking, %d shared a place\n",
                rooms, visited.size(), shift, cells.size(), jumps, wrong, 100.0 * walking / seen, together);
    CHECK(shift > 50 && !cells.empty() && walking > 0);
    CHECK(jumps == 0);
    CHECK(wrong == 0);
    // Watching changes nothing, and a saved city goes on in the same way.
    Simulation a, b;
    CHECK(a.load(half).empty() && b.load(half).empty());
    for (int n = 0; n < 60; ++n) {
        a.advance(kMinute);
        const std::string view = interiorJson(a, w.society.stays.front().building);
        CHECK(view.find("\"rooms\":[") != std::string::npos);
    }
    b.advance(kHour);
    CHECK(a.save() == b.save());
    for (const auto& house : w.buildings)
        if (house.kind == BuildingKind::House && house.occupants > 0) { // no camera in a home
            CHECK(interiorJson(s, house.id).find("\"private\":1") != std::string::npos);
            break;
        }
}

/// Encounters in towns with quick tempers: what is recorded second by second is what happened to these people at that place, the
/// course differs from one to the next, and a saved city goes on in the middle of one.
void encounter() {
    std::map<std::string, int> ends, kinds;
    std::mutex sums;
    std::atomic<int> officersHurt = 0, back = 0, teams = 0, refused = 0, moved = 0, hits = 0, misses = 0, total = 0, saves = 0;
    std::atomic<uint64_t> next = 70;
    const auto angry = [](uint64_t seed) {
        Simulation s = city(seed);
        for (auto& p : s.w.society.people)
            p.impulse = 0.6 + 0.4 * p.impulse, p.conscience *= 0.4, p.anger = std::max(p.anger, 0.5);
        return s;
    };
    const auto town = [&](uint64_t seed) {
        Simulation s = angry(seed);
        World& w = s.w;
        const Society& y = w.society;
        const auto place = [&](int64_t key, double& a, double& b) {
            double h;
            s.bodyPosition(key % 4 == 2 ? at(w.people, static_cast<Id>(key / 4)).body
                                        : at(w.civilians, static_cast<Id>(key / 4)).body,
                           a, b, h);
        };
        size_t read = 0;
        SimTime last = 0;
        std::map<Id, std::vector<Moment>> course;
        std::map<int64_t, SimTime> brought; // hurt in a fight between two groups, before the police dealt with them
        std::map<Id, std::pair<ContactStage, SimTime>> stages;
        bool amid = false, team = false;
        while (w.now < 12 * kDay) {
            const bool on = std::any_of(y.contacts.rbegin(), y.contacts.rend(), [&](const PoliceContact& k) {
                return k.standoff && k.stage != ContactStage::Over && k.stage != ContactStage::Transport;
            });
            s.advance(on ? 1 : 10);
            CHECK(y.moments.size() <= 4000);
            // New ones since the last look, whatever has been dropped at the front.
            read = y.moments.size();
            while (read > 0 && y.moments[read - 1].t > last) --read;
            for (size_t i = read; i < y.moments.size(); ++i) {
                const Moment& m = y.moments[i];
                if (m.contact < 0) { // two groups who fight each other; `factions` looks at those
                    const Id clash = clashKey(0) - m.contact;
                    CHECK(m.t <= w.now && clash >= 0 && clash < sizeOf(y.clashes));
                    if (m.kind == MomentKind::Wounded || m.kind == MomentKind::Fall) brought[m.who] = m.t;
                    continue;
                }
                CHECK(m.t <= w.now && m.contact >= 0 && m.contact < sizeOf(y.contacts) && m.who % 4 != m.target % 4);
                const PoliceContact& k = at(y.contacts, m.contact);
                CHECK((m.who % 4 == 1 ? m.who : m.target) == 4 * int64_t{k.civilian} + 1);
                if (on && m.t == w.now && m.kind != MomentKind::Board) { // where the body is
                    double a, b;
                    place(m.who, a, b);
                    CHECK(std::hypot(a - m.x, b - m.y) < 6);
                }
                const double apart = std::hypot(m.x - m.tx, m.y - m.ty);
                if (m.kind == MomentKind::Grapple || m.kind == MomentKind::Restrained) CHECK(apart < 3);
                if (m.kind == MomentKind::Attack && m.tool == "near") CHECK(apart < 2.5);
                if (m.kind == MomentKind::Attack || m.kind == MomentKind::Force) ++(m.effect ? hits : misses);
                course[m.contact].push_back(m);
            }
            last = w.now;
            for (const auto& k : y.contacts) { // no to and fro between running and standing
                if (k.stage == ContactStage::Over) continue;
                const auto i = stages.find(k.id);
                if (i != stages.end() && i->second.first == ContactStage::Chase && k.stage == ContactStage::Standoff)
                    CHECK(k.since - i->second.second >= 5);
                stages[k.id] = {k.stage, k.since};
            }
            for (const auto& k : y.contacts) {
                const bool now = k.standoff && k.stage == ContactStage::Standoff;
                if (!now || (amid && (team || k.teamStage < TeamStage::Formed))) continue;
                (k.teamStage >= TeamStage::Formed ? team : amid) = true;
                Simulation copy;
                CHECK(copy.load(s.save()).empty());
                Simulation steps = copy;
                copy.advance(10 * kMinute); // in one go and second by second
                for (int n = 0; n < 10 * kMinute; ++n) steps.advance(1);
                CHECK(copy.save() == steps.save());
                ++saves;
                break;
            }
        }
        std::lock_guard<std::mutex> lock(sums);
        for (const auto& [id, list] : course) {
            const PoliceContact& k = at(y.contacts, id);
            SimTime cuffed = -1, fell = -1;
            if (const auto i = brought.find(4 * int64_t{k.civilian} + 1); i != brought.end() && i->second <= list.front().t)
                fell = i->second;
            for (const Moment& m : list) {
                ++kinds[kMomentNames[idx(m.kind)]];
                if (m.kind == MomentKind::Restrained) cuffed = m.t;
                if (m.kind == MomentKind::Fall || m.kind == MomentKind::Wounded) fell = m.t;
                if (m.kind == MomentKind::Board) CHECK(cuffed >= 0 && cuffed <= m.t);
                if (m.kind == MomentKind::HandOver) CHECK(fell >= 0 && fell <= m.t);
            }
            if (k.standoff) ++total, ends[k.stage == ContactStage::Over ? k.outcome : "still going on"]++;
        }
        for (const auto& p : y.patients)
            if (p.officer != kNone) {
                ++officersHurt;
                CHECK(p.civilian == kNone && at(w.people, p.officer).body.health > 0);
                back +=
                    p.stage == CareStage::Over && p.until <= w.now && !at(w.people, p.officer).body.at.is(PlaceKind::Point, 0);
            }
        // The record of an encounter leads to its shots and to its inquiry, and says nothing that only the city knows.
        const std::string view = stateJson(s);
        const size_t from = view.find("\"encounters\":[{"), to = view.find("\"operations\":", from);
        CHECK(from != std::string::npos && to != std::string::npos);
        const std::string record = view.substr(from, to - from);
        for (auto k = y.contacts.rbegin(); k != y.contacts.rend(); ++k) {
            if (!k->standoff) continue;
            const size_t at_ = record.find("{\"id\":" + std::to_string(k->id) + ",");
            CHECK(at_ != std::string::npos);
            const auto rounds =
                std::count_if(y.discharges.begin(), y.discharges.end(), [&](const Discharge& d) { return d.contact == k->id; });
            CHECK(record.compare(record.find("\"rounds\":", at_), 9 + std::to_string(rounds).size(),
                                 "\"rounds\":" + std::to_string(rounds)) == 0);
            break;
        }
        CHECK(record.find("\"truth\"") == std::string::npos && record.find("carries") == std::string::npos);
        teams += y.stats.teams, refused += y.stats.teamsRefused, moved += y.stats.teamsMoved;
    };
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 81;) town(seed); // a team arrives in time in about one of twenty
        });
    for (auto& x : all) x.join();
    for (const auto& [what, n] : ends) std::printf("  %s: %d\n", what.c_str(), n);
    for (const auto& [what, n] : kinds) std::printf("  %s %d,", what.c_str(), n);
    std::printf(
        "\n  %d encounters, %d teams came, %d refused, %d went forward; %d hits, %d misses; %d officers hurt, %d cared for; "
        "%d saved in the middle\n",
        +total, +teams, +refused, +moved, +hits, +misses, +officersHurt, +back, +saves);
    CHECK(total > 40 && ends.size() >= 4 && teams > 0 && refused > 0 && hits > 5 && misses > 5 && officersHurt > 0 && back > 0);
    for (const auto& [what, n] : ends) CHECK(n < total * 3 / 4); // no end is the rule
    for (const char* kind :
         {"call", "show", "put_down", "attack", "force", "fall", "grapple", "restrained", "board", "flee", "aid"})
        CHECK(kinds.count(kind));
}

/// Officers go in where somebody will not come out: from room to room, a find in one of them or an empty house, and the way back
/// out to the street, the same for whoever looks at the plan of the house and for whoever looks at the street.
/// Somebody with a weapon is found in a room: the officers hold at its door, others come in on foot, and whoever is hurt is
/// treated where they lie. Everybody walks in and out through the building; nobody appears at the other end of it. Each search is
/// played with many rolls of the dice.
void indoors() {
    std::mutex sums;
    std::atomic<int> held = 0, joined = 0, treated = 0, sheltered = 0, walked = 0, leaps = 0, searches = 0, recorded = 0,
                     missed = 0;
    std::map<std::string, int> ends;
    std::vector<std::string> starts;
    const auto play = [&](const std::string& start, uint64_t dice) {
        Simulation s;
        CHECK(s.load(start).empty());
        World& w = s.w;
        Society& y = w.society;
        y.rng = Rng(dice);
        std::map<Id, Seen> seen;
        std::set<Id> met, cared;
        bool saved = false;
        const auto where = [&](Id officer, Seen& at_) {
            const Place& here = at(w.people, officer).body.at;
            at_.t = w.now;
            if (here.kind == PlaceKind::Point) return at_.x = here.x, at_.y = here.y, true;
            if (here.kind != PlaceKind::Building) return false;
            for (const auto& stay : y.stays)
                if (stay.who == 4 * int64_t{officer} + 2 && stay.building == here.id) {
                    const Interior& plan = s.interior(here.id);
                    const IndoorSpot spot = indoorAt(plan, stay, w.now);
                    return plan.toWorld(spot.p, spot.q, at_.x, at_.y), true;
                }
            return false;
        };
        for (const SimTime end = w.now + 40 * kMinute; w.now < end;) {
            s.advance(1);
            for (const auto& k : y.contacts) {
                if (k.building == kNone || k.stage != ContactStage::Standoff) continue;
                held += met.insert(k.id).second;
                if (const int n = sizeOf(k.helpers); n > joined) joined = n;
                const Building& b = at(w.buildings, k.building);
                const Place& them = at(w.civilians, k.civilian).body.at;
                CHECK(std::hypot(them.x - b.x, them.y - b.y) < std::hypot(b.width, b.depth) / 2 + 0.5);
                for (const auto& v : k.views) sheltered += v.sheltered;
                if (saved || w.now - k.since < 3) continue;
                saved = true;
                const std::string plan = interiorJson(s, k.building); // who looks at the plan sees them in the room
                CHECK(plan.find("\"key\":" + std::to_string(4 * int64_t{k.civilian} + 1)) != std::string::npos);
                CHECK(plan.find("\"key\":" + std::to_string(4 * int64_t{k.officer} + 2)) != std::string::npos);
                Simulation copy;
                CHECK(copy.load(s.save()).empty());
                Simulation steps = copy, filmed = copy;
                copy.advance(10 * kMinute);
                Recorder film; // a recording has the plan once and those who are there every second, and changes nothing
                film.advance(filmed, 10 * kMinute);
                CHECK(filmed.save() == copy.save());
                for (const auto& r : film.all()) {
                    if (r.about != k.id) continue;
                    int inside = 0, plans = 0;
                    for (const auto& f : r.frames) {
                        const size_t at_ = f.find("\"inside\":{");
                        if (at_ == std::string::npos) continue;
                        plans += f.find("\"rooms\":[", at_) != std::string::npos;
                        CHECK(++inside > 1 || plans == 1);
                    }
                    CHECK(inside == 0 || plans == 1);
                    recorded += inside;
                }
                for (int n = 0; n < 10 * kMinute; ++n) steps.advance(1);
                CHECK(copy.save() == steps.save());
            }
            for (const auto& d : y.discharges)
                if (d.t == w.now && !d.hit && d.contact >= 0 && at(y.contacts, d.contact).building != kNone) {
                    const Id them = static_cast<Id>(d.target / 4); // a miss goes past them to the wall
                    const Place& aim = d.target % 4 == 2 ? at(w.people, them).body.at : at(w.civilians, them).body.at;
                    ++missed;
                    CHECK(d.building == at(y.contacts, d.contact).building);
                    CHECK(std::hypot(d.tx - d.x, d.ty - d.y) > std::hypot(aim.x - d.x, aim.y - d.y) - 2.5);
                }
            for (const auto& p : y.patients) {
                if (p.in.building == kNone || p.stage != CareStage::Treating || !cared.insert(p.id).second) continue;
                const Place& a = at(w.people, p.medic).body.at;
                const Place& b = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
                CHECK(std::hypot(a.x - b.x, a.y - b.y) < 2);
                ++treated;
            }
            for (const auto& u : w.units) {
                if (u.status != UnitStatus::OnScene) continue;
                for (Id q : u.crew) {
                    Seen now;
                    if (!where(q, now)) continue;
                    if (const auto i = seen.find(q); i != seen.end() && w.now - i->second.t == 1) {
                        ++walked;
                        if (std::hypot(now.x - i->second.x, now.y - i->second.y) > 8) {
                            ++leaps;
                            std::printf("  officer %d leaps at %lld, dice %d: (%.0f %.0f) to (%.0f %.0f)\n", q,
                                        static_cast<long long>(w.now), static_cast<int>(dice), i->second.x, i->second.y, now.x,
                                        now.y);
                        }
                    }
                    seen[q] = now;
                }
            }
        }
        std::lock_guard<std::mutex> lock(sums);
        for (Id k : met)
            if (at(y.contacts, k).stage == ContactStage::Over) ++ends[at(y.contacts, k).outcome];
    };
    const auto inParallel = [](int count, const auto& work) {
        std::atomic<int> next = 0;
        std::vector<std::thread> all;
        for (int n = 0; n < 3; ++n)
            all.emplace_back([&] {
                for (int k; (k = next++) < count;) work(k);
            });
        for (auto& x : all) x.join();
    };
    inParallel(36, [&](int town) {
        Simulation s = city(static_cast<uint64_t>(town) + 1);
        World& w = s.w;
        std::set<Id> kept;
        while (w.now < 9 * kDay && kept.size() < 3) {
            for (const auto& o : w.society.operations) {
                if (o.stage != OpStage::Travel) continue;
                Character& p = at(w.society.people, o.suspect); // people who will not open and have got hold of something
                p.impulse = 0.8, p.anger = 0.95, p.conscience = 0, at(w.civilians, o.suspect).trust = 0.05;
                if (p.network == kNone) p.network = 0;
                at(w.regional.networks, p.network).arms = 5;
            }
            s.advance(10);
            for (const auto& o : w.society.operations)
                if (o.inside && o.stage == OpStage::Encounter && o.contact == kNone && kept.insert(o.id).second) {
                    std::lock_guard<std::mutex> lock(sums);
                    starts.push_back(s.save());
                }
        }
    });
    std::sort(starts.begin(), starts.end());
    searches = sizeOf(starts);
    constexpr int kDice = 32; // more people come out to the negotiators, so there are fewer searches to play
    inParallel(searches * kDice, [&](int k) { play(starts[static_cast<size_t>(k / kDice)], 100 + static_cast<uint64_t>(k)); });
    for (const auto& [what, n] : ends) std::printf("  %s %d,", what.c_str(), n);
    std::printf(" %d searches; %d times officers held at the door of a room, up to %d crews came in as well, %d treated inside; "
                "%d seconds on foot, %d leaps, %d pictures of rooms recorded, %d shots into a wall\n",
                +searches, +held, +joined, +treated, +walked, +leaps, +recorded, +missed);
    CHECK(searches > 3 && held > 4 && joined > 0 && sheltered > 50 && treated > 0 && ends.size() > 1);
    CHECK(walked > 5000 && leaps == 0 && recorded > 20 && missed > 0);
}

void entry() {
    std::map<std::string, int> ends;
    std::mutex sums;
    std::atomic<int> entries = 0, rooms = 0, held = 0;
    std::atomic<uint64_t> next = 1;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed);
        World& w = s.w;
        const Society& y = w.society;
        const auto place = [&](int64_t key, double& a, double& b) {
            double h;
            s.bodyPosition(at(w.civilians, static_cast<Id>(key / 4)).body, a, b, h);
        };
        std::map<Id, bool> entered; // and whether what happened inside has been saved in the middle
        while (w.now < 9 * kDay) {
            bool in = false;
            for (const auto& o : y.operations) {
                in |= o.inside && o.stage != OpStage::Over;
                if (o.inside && o.contact == kNone) at(w.society.people, o.suspect).impulse = 1; // and lose their nerve then
                if (o.stage != OpStage::Travel) continue;
                Character& p = at(w.society.people, o.suspect); // people who will not open
                p.impulse = 0.35, p.anger = 0.95, p.conscience = 0.1, at(w.civilians, o.suspect).trust = 0.05;
            }
            s.advance(in ? 1 : 10);
            for (const auto& o : y.operations) {
                if (!o.inside || o.stage == OpStage::Over) continue;
                const bool fresh = !entered.count(o.id);
                bool& kept = entered[o.id];
                if (o.contact == kNone) { // from room to room, seen by whoever looks at the plan and not from the street
                    int here = 0;
                    for (Id c : at(w.units, o.entrant).crew) {
                        const int64_t key = 4 * int64_t{c} + 2;
                        if (!at(w.people, c).body.at.is(PlaceKind::Building, o.building)) continue;
                        ++here;
                        const auto stay =
                            std::find_if(y.stays.begin(), y.stays.end(), [&](const Stay& x) { return x.who == key; });
                        CHECK(stay != y.stays.end() && stay->building == o.building && stay->room == o.room);
                    }
                    CHECK(here > 0 && !std::count(o.looked.begin(), o.looked.end(), o.room));
                } else if (const PoliceContact& k = at(y.contacts, o.contact); k.building != kNone) {
                    const Building& b = at(w.buildings, o.building);
                    double px, py;
                    place(4 * int64_t{k.civilian} + 1, px, py);
                    CHECK(k.building == o.building && std::hypot(px - b.x, py - b.y) < std::hypot(b.width, b.depth) / 2 + 3);
                    for (const auto& e : visibleEntities(s, b.x, b.y, {})) CHECK(e.key != 4 * int64_t{k.civilian} + 1);
                    if (!kept) {
                        const std::string seen = interiorJson(s, o.building);
                        CHECK(seen.find(std::to_string(4 * int64_t{k.civilian} + 1)) != std::string::npos);
                    }
                }
                if (fresh || (!kept && o.contact != kNone)) {
                    if (o.contact != kNone) kept = true;
                    Simulation copy;
                    CHECK(copy.load(s.save()).empty());
                    Simulation steps = copy;
                    copy.advance(5 * kMinute);
                    for (int n = 0; n < 5 * kMinute; ++n) steps.advance(1);
                    CHECK(copy.save() == steps.save());
                }
            }
        }
        std::lock_guard<std::mutex> lock(sums);
        for (const auto& k : y.contacts) CHECK(k.stage != ContactStage::Over || k.building == kNone);
        for (const auto& [id, kept] : entered) {
            const Operation& o = at(y.operations, id);
            ++entries, rooms += sizeOf(o.looked), held += kept;
            if (o.stage == OpStage::Over) ++ends[kOpResultNames[idx(o.result)]];
        }
    };
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 24;) town(seed);
        });
    for (auto& x : all) x.join();
    for (const auto& [what, n] : ends) std::printf("  %s %d,", what.c_str(), n);
    std::printf(" %d entries, %d rooms searched in vain, %d people found or met\n", +entries, +rooms, +held);
    CHECK(entries > 8 && rooms > entries / 2 && ends.size() > 1);
    for (const auto& [what, n] : ends) CHECK(n < entries);
}

/// How often something happens is a setting. What people may do, and how it can end, is the same in all three.
void profiles() {
    struct Sum {
        std::atomic<int> grave = 0, lawful = 0, standoffs = 0, yielded = 0, arrests = 0, treated = 0, meetings = 0, cases = 0,
                         armed = 0;
    };
    std::array<Sum, 3> sum;
    const auto town = [&](size_t profile, uint64_t seed) {
        Simulation s = city(seed, static_cast<Profile>(profile));
        s.advance(6 * kDay);
        const World& w = s.w;
        Sum& n = sum[profile];
        for (const auto& i : w.incidents) {
            const IncidentTypeDef& t = at(w.scenario.incidentTypes, i.type);
            n.grave += t.key == "violent_crime" || t.key == "armed_incident";
            n.lawful += t.lawful;
            // A lawful assembly keeps its name. Disorder that grows from it is an incident of its own.
            if (t.lawful) CHECK(i.reportedType == i.type || i.certainty < 1);
        }
        n.standoffs += w.society.stats.standoffs, n.yielded += w.society.stats.yielded, n.arrests += w.society.stats.arrests;
        n.treated += w.society.stats.treated, n.meetings += w.society.stats.clashes;
        n.cases += static_cast<int>(w.society.cases.size());
        for (const auto& k : w.society.contacts) n.armed += k.carries == Carries::Weapon;
        // The setting is part of the city, and the city goes on from a saved game as if nothing had happened.
        const std::string half = s.save();
        CHECK((half.find("\"profile\":") != std::string::npos) == (profile > 0));
        Simulation t;
        CHECK(t.load(half).empty() && t.w.scenario.tuning.profile == w.scenario.tuning.profile && t.stateHash() == s.stateHash());
        if (seed == 1) {
            s.advance(12 * kHour), t.advance(12 * kHour);
            CHECK(t.stateHash() == s.stateHash());
        }
    };
    std::atomic<int> next = 0;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (int job; (job = next++) < 18;) town(static_cast<size_t>(job % 3), static_cast<uint64_t>(job / 3 + 1));
        });
    for (auto& a : all) a.join();
    for (size_t p = 0; p < 3; ++p) {
        const Sum& n = sum[p];
        std::printf(
            "  %s: %d violent, %d lawful assemblies, %d armed, %d standoffs, %d gave up, %d arrests, %d treated, %d meetings, "
            "%d cases\n",
            kProfileNames[p], n.grave.load(), n.lawful.load(), n.armed.load(), n.standoffs.load(), n.yielded.load(),
            n.arrests.load(), n.treated.load(), n.meetings.load(), n.cases.load());
        CHECK(n.arrests > 0 && n.treated > 0 && n.cases > 0);
    }
    CHECK(sum[0].grave < sum[1].grave && sum[1].grave < sum[2].grave);
    CHECK(sum[0].standoffs < sum[1].standoffs && sum[1].standoffs < sum[2].standoffs);
    CHECK(sum[1].yielded > 0 && sum[2].yielded > 0 && sum[1].yielded * 3 > sum[1].standoffs); // words still count
    CHECK(sum[2].meetings > sum[0].meetings);
    CHECK(sum[2].lawful < 2 * sum[0].lawful + 6); // nobody assembles because the city is more violent

    // It can be changed while the city lives, as a command on record like every other.
    Simulation s = city(4);
    s.advance(kHour);
    Command c;
    c.type = CommandType::SetProfile, c.a = 2;
    CHECK(s.apply(c).empty() && s.w.scenario.tuning.profile == Profile::HighIntensity);
    CHECK(s.w.commands.back().type == CommandType::SetProfile);
    c.a = 3;
    CHECK(!s.apply(c).empty() && s.w.scenario.tuning.profile == Profile::HighIntensity);
}

/// Negotiators, medics, rescue crews and technicians: people of real divisions in their own vehicles, asked for by those at the
/// scene, and with a part in how it ends.
void specialists() {
    std::array<std::atomic<int>, 4> fielded{}, asked{}, came{}, helped{};
    std::atomic<int> devices = 0, tended = 0, rescued = 0, observed = 0, talked = 0;
    std::atomic<bool> saved = false;
    const auto town = [&](uint64_t seed) {
        Simulation s = city(seed, Profile::HighIntensity);
        World& w = s.w;
        std::set<Id> set, seen;
        SimTime looked = 0;
        while (w.now < 4 * kDay) {
            if (w.now - looked > 40 * kMinute) { // the minister can look at any time, also after a team has gone home
                looked = w.now;
                CHECK(w.society.supports.empty() == (stateJson(s).find("\"specialists\":[") == std::string::npos));
            }
            bool busy = false;
            for (auto& k : w.society.contacts) {
                if (k.stage == ContactStage::Standoff && k.building == kNone && set.insert(k.id).second) { // somebody who stays
                    k.carries = Carries::Weapon, k.shown = true, k.nerve = 0.8, k.stance = Stance::Holding;
                    if (k.id % 3 == 0) k.distant = true, k.tries = 4;
                }
                busy |= k.stage == ContactStage::Standoff;
            }
            s.advance(busy ? 4 : 60);
            for (const auto& u : w.units) {
                const int kind = u.status == UnitStatus::OffDuty ? -1 : s.specialistOf(u);
                if (kind < 0) continue;
                const Id d = at(w.establishment.vehicleDivision, u.vehicle);
                CHECK(at(w.establishment.divisions, d).agency == u.agency);
                if (s.standsBack(u)) // nobody else drives it
                    for (Id p : u.crew) CHECK(at(w.establishment.members, p).division == d);
                if (seen.insert(u.id * 4 + kind).second) ++fielded[static_cast<size_t>(kind)];
            }
            for (const auto& x : w.society.supports) {
                if (!x.up) continue;
                const est::Item& i = at(w.establishment.items, x.item);
                CHECK(i.person == x.carrier && at(w.people, x.carrier).unit == x.unit && i.agency == x.agency);
                ++devices;
                const std::string view = entitiesJson(s, x.x, x.y, {});
                CHECK(view.find("\"devices\":[{") != std::string::npos);
                if (!saved.exchange(true)) { // in the middle of it
                    Simulation t, u;
                    const std::string half = s.save();
                    CHECK(t.load(half).empty() && u.load(half).empty() &&
                          t.w.society.supports.size() == w.society.supports.size());
                    for (int n = 0; n < 60; ++n) t.advance(10);
                    u.advance(600);
                    CHECK(t.stateHash() == u.stateHash());
                }
            }
        }
        for (const auto& x : w.society.supports) {
            const auto k = static_cast<size_t>(x.kind);
            ++asked[k], came[k] += x.arrived > 0, helped[k] += x.helped > 0;
            CHECK(x.arrived == 0 || (x.sent >= x.asked && x.arrived > x.sent && x.unit != kNone && x.agency != kNone));
            CHECK((x.stage != SupportStage::Over && x.stage != SupportStage::Refused) || (!x.outcome.empty() && !x.up));
            if (x.stage == SupportStage::Over) CHECK(x.patient == kNone); // nobody is left in somebody's arms
        }
        const SocietyStats& q = w.society.stats;
        tended += q.tended, rescued += q.rescued, observed += q.observed, talked += q.negotiated;
    };
    std::atomic<uint64_t> next = 1;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (uint64_t seed; (seed = next++) <= 14;) town(seed);
        });
    for (auto& a : all) a.join();
    for (size_t k = 0; k < 4; ++k) {
        std::printf("  %s: %d crews fielded, %d times asked for, %d came, %d made a difference\n", kSpecialismNames[k],
                    fielded[k].load(), asked[k].load(), came[k].load(), helped[k].load());
        CHECK(fielded[k] > 3 && asked[k] > 3 && came[k] > 1);
    }
    std::printf("  %d gave up to a negotiator, %d treated under protection, %d brought out, %d kept in view\n", talked.load(),
                tended.load(), rescued.load(), observed.load());
    CHECK(talked > 0 && tended + rescued > 0 && observed > 0 && devices > 0 && saved);
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{{"crowd", crowd},
                                                   {"apart", apart},
                                                   {"indoors", indoors},
                                                   {"crime", crime},
                                                   {"contact", contact},
                                                   {"assembly", assembly},
                                                   {"judgement", judgement},
                                                   {"saves", saves},
                                                   {"sanity", sanity},
                                                   {"threat", threat_},
                                                   {"standoff", standoff},
                                                   {"pace", pace},
                                                   {"inquiry", inquiry},
                                                   {"alarm", alarm},
                                                   {"scene", scene},
                                                   {"firearms", firearms},
                                                   {"factions", factions},
                                                   {"profiles", profiles},
                                                   {"specialists", specialists},
                                                   {"natural", natural},
                                                   {"operations", operations},
                                                   {"engagements", engagements},
                                                   {"onfoot", onfoot},
                                                   {"replay", replay},
                                                   {"law", law},
                                                   {"emergency", emergency},
                                                   {"operation", operation},
                                                   {"tactics", tactics},
                                                   {"interior", interior},
                                                   {"plots", plots},
                                                   {"acceptance", acceptance},
                                                   {"encounter", encounter},
                                                   {"entry", entry}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks.load(), failures.load());
    return failures ? 1 : 0;
}
