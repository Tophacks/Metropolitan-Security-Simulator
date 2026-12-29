// SPDX-License-Identifier: Apache-2.0
// Residents as characters in Town12: offences that somebody commits and perhaps nobody notices, police contact, custody,
// casualties and assemblies. Everything is watched second by second, as a camera would see it: nobody may appear out of nowhere.
#include "Institutions/Fleet.h"
#include "Physics/Crowd.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

using namespace metro;

namespace {

int failures = 0, checks = 0;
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
    for (SimTime end = 16 * kDay; w.now < end && done.size() < 3;) {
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

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{{"crowd", crowd},       {"crime", crime},         {"contact", contact},
                                                   {"assembly", assembly}, {"judgement", judgement}, {"saves", saves},
                                                   {"sanity", sanity}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks, failures);
    return failures ? 1 : 0;
}
