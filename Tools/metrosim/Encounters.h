// SPDX-License-Identifier: Apache-2.0
#pragma once
// What a player can see of danger in a city that is left alone, for each profile. It only looks: nothing in the city is changed,
// and it does not need a view. Crimes that are only reported are kept apart from encounters that somebody could watch.
#include "Establishment/Establishment.h"
#include "World/Simulation.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace metro {

struct EncounterReport {
    static constexpr size_t kKinds = static_cast<size_t>(Specialism::Count);
    double days = 0;
    int incidents = 0, violentReports = 0, reported = 0;                           ///< on paper
    int standoffs = 0, armed = 0, distant = 0, clashes = 0, open = 0, indoors = 0; ///< to be seen
    int finished = 0, unfinished = 0, discharges = 0, struck = 0, treated = 0, deaths = 0, arrests = 0, yielded = 0;
    int responseTeams = 0, responseRefused = 0;
    double busy = 0, longestQuiet = 0; ///< share of the time in which there is something to see; days
    std::vector<double> lasted;        ///< seconds
    struct Team {
        int divisions = 0, asked = 0, sent = 0, arrived = 0, helped = 0;
        double ready = 0; ///< share of the hours in which one is on duty and could be sent
        std::map<std::string, int> ends;
        std::vector<double> took; ///< seconds from the request to the arrival
    };
    std::array<Team, kKinds> team;
    std::map<std::string, int> outcomes;
    std::set<Id> districts;
};

inline EncounterReport watchEncounters(Simulation& sim, double days) {
    EncounterReport r;
    const World& w = sim.w;
    const SimTime begin = w.now, end = begin + static_cast<SimTime>(days * static_cast<double>(kDay));
    std::map<Id, SimTime> fights, meetings; // since when
    std::set<Id> done;
    SimTime looked = begin, quiet = begin;
    int looks = 0;
    double busy = 0;
    size_t firstIncident = w.incidents.size();
    const SocietyStats before = w.society.stats;
    while (w.now < end) {
        const bool on = !fights.empty() || !meetings.empty();
        const SimTime step = on ? 5 : 30;
        sim.advance(std::min(step, end - w.now));
        if (on) busy += static_cast<double>(step);
        for (const auto& k : w.society.contacts) {
            const auto known = fights.find(k.id);
            if (k.stage == ContactStage::Standoff && known == fights.end() && !done.count(k.id)) {
                fights[k.id] = w.now;
                if (!on) r.longestQuiet = std::max(r.longestQuiet, static_cast<double>(w.now - quiet) / kDay);
                ++r.standoffs, r.armed += k.carries == Carries::Weapon, r.distant += k.distant, r.indoors += k.building != kNone;
                r.districts.insert(at(w.incidents, k.incident).district);
            } else if (known != fights.end() && k.stage != ContactStage::Standoff) {
                r.lasted.push_back(static_cast<double>(w.now - known->second));
                fights.erase(known), done.insert(k.id), ++r.finished, quiet = w.now;
            }
        }
        for (const auto& c : w.society.clashes) {
            const auto known = meetings.find(c.id);
            if (c.stage == ClashStage::Open && known == meetings.end()) {
                meetings[c.id] = w.now, ++r.open;
                if (!on) r.longestQuiet = std::max(r.longestQuiet, static_cast<double>(w.now - quiet) / kDay);
                r.districts.insert(c.district);
            } else if (known != meetings.end() && c.stage == ClashStage::Over) {
                r.lasted.push_back(static_cast<double>(w.now - known->second));
                ++r.outcomes["groups: " + c.outcome];
                meetings.erase(known), ++r.finished, quiet = w.now;
            }
        }
        if (w.now - looked < kHour) continue;
        looked = w.now, ++looks;
        std::array<bool, EncounterReport::kKinds> free{};
        for (const auto& u : w.units) {
            if (u.status == UnitStatus::OffDuty || u.crew.empty()) continue;
            if (const int kind = sim.specialistOf(u); kind >= 0) free[static_cast<size_t>(kind)] = true;
        }
        for (size_t k = 0; k < free.size(); ++k) r.team[k].ready += free[k];
    }
    r.longestQuiet = std::max(r.longestQuiet, static_cast<double>(w.now - quiet) / kDay);
    r.unfinished = static_cast<int>(fights.size() + meetings.size());
    r.days = days, r.busy = busy / static_cast<double>(std::max<SimTime>(1, end - begin));
    for (size_t i = firstIncident; i < w.incidents.size(); ++i) {
        const std::string& key = at(w.scenario.incidentTypes, w.incidents[i].type).key;
        ++r.incidents;
        r.violentReports += key == "violent_crime" || key == "armed_incident" || key == "homicide";
    }
    const SocietyStats& s = w.society.stats;
    r.reported = s.reported - before.reported, r.clashes = s.clashes - before.clashes;
    r.discharges = s.discharges - before.discharges, r.treated = s.treated - before.treated;
    r.deaths = s.deaths - before.deaths, r.arrests = s.arrests - before.arrests, r.yielded = s.yielded - before.yielded;
    r.responseTeams = s.teams - before.teams, r.responseRefused = s.teamsRefused - before.teamsRefused;
    for (const auto& d : w.society.discharges) r.struck += d.hit;
    for (const auto& k : w.society.contacts)
        if (k.standoff && k.stage == ContactStage::Over && done.count(k.id)) ++r.outcomes["police: " + k.outcome];
    using D = est::DivisionKind;
    static constexpr D kinds[] = {D::Negotiation, D::TacticalMedical, D::ArmouredRescue, D::TechnicalSupport};
    for (size_t k = 0; k < r.team.size(); ++k) {
        auto& t = r.team[k];
        t.ready /= std::max(1, looks);
        for (const auto& d : w.establishment.divisions)
            t.divisions += d.kind == kinds[k] && d.status != est::DivisionStatus::Dissolved;
        for (const auto& x : w.society.supports) {
            if (static_cast<size_t>(x.kind) != k || x.asked < begin) continue;
            ++t.asked, t.sent += x.sent > 0, t.arrived += x.arrived > 0, t.helped += x.helped > 0;
            if (x.arrived > 0) t.took.push_back(static_cast<double>(x.arrived - x.asked));
            ++t.ends[x.outcome.empty() ? "still going on" : x.outcome];
        }
    }
    return r;
}

inline double middleOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

inline void printEncounters(const EncounterReport& r, const std::string& profile, unsigned long long seed) {
    const auto pairs = [](const std::map<std::string, int>& m) {
        std::string out = "{";
        for (const auto& [k, n] : m) out += (out.size() > 1 ? ",\"" : "\"") + k + "\":" + std::to_string(n);
        return out + "}";
    };
    std::printf("{\"profile\":\"%s\",\"seed\":%llu,\"days\":%g,\"incidents\":%d,\"violent_reports\":%d,\"crimes_reported\":%d,"
                "\"standoffs\":%d,\"armed\":%d,\"distant\":%d,\"indoors\":%d,\"meetings\":%d,\"open_clashes\":%d,\"finished\":%d,"
                "\"unfinished\":%d,\"discharges\":%d,\"hits\":%d,\"treated\":%d,\"deaths\":%d,\"arrests\":%d,\"gave_up\":%d,"
                "\"response_teams\":%d,\"response_teams_refused\":%d,\"visible_share\":%.5f,\"longest_quiet_days\":%.2f,"
                "\"median_seconds\":%.0f,\"districts\":%zu,\"outcomes\":%s,\"teams\":{",
                profile.c_str(), seed, r.days, r.incidents, r.violentReports, r.reported, r.standoffs, r.armed, r.distant,
                r.indoors, r.clashes, r.open, r.finished, r.unfinished, r.discharges, r.struck, r.treated, r.deaths, r.arrests,
                r.yielded, r.responseTeams, r.responseRefused, r.busy, r.longestQuiet, middleOf(r.lasted), r.districts.size(),
                pairs(r.outcomes).c_str());
    for (size_t k = 0; k < r.team.size(); ++k) {
        const auto& t = r.team[k];
        std::printf("%s\"%s\":{\"divisions\":%d,\"on_duty_share\":%.3f,\"asked\":%d,\"sent\":%d,\"arrived\":%d,\"helped\":%d,"
                    "\"median_seconds_to_arrive\":%.0f,\"ends\":%s}",
                    k ? "," : "", kSpecialismNames[k], t.divisions, t.ready, t.asked, t.sent, t.arrived, t.helped,
                    middleOf(t.took), pairs(t.ends).c_str());
    }
    std::printf("}}\n");
}

} // namespace metro
