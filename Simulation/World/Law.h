// SPDX-License-Identifier: Apache-2.0
// Fictional legislation. A scenario carries its Acts as data; every section names a rule that the engine asks before it decides
// something (Institutions/Law.cpp). What the law permits and what people do are separate: a breach is written down as a fact that
// nobody knows about until somebody finds it.
#pragma once

#include "Core/Rng.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro {

/// One rule. `matters` are incident types or, for federal offences, kinds of offence. Empty lists match everything.
struct SectionDef {
    std::string id, title, text, rule;
    std::vector<std::string> matters, tiers, agencies;
    double value = 0;
};
template <class A> void io(A& a, SectionDef& v) {
    a("id", v.id);
    a("title", v.title);
    a("text", v.text);
    a("rule", v.rule);
    a("matters", v.matters);
    a("tiers", v.tiers);
    a("agencies", v.agencies);
    a("value", v.value);
}
struct ActDef {
    std::string key, title;
    int version = 1;
    std::vector<SectionDef> sections;
};
template <class A> void io(A& a, ActDef& v) {
    a("key", v.key);
    a("title", v.title);
    a("version", v.version);
    a("sections", v.sections);
}

/// Every rule that the engine knows. A scenario that names another one is refused, so no section can be mere text.
constexpr const char* kLawRules[] = {
    "leads",                 ///< who may hold primary responsibility for a matter
    "concurrent",            ///< matters in which any police service may join another one without a request
    "arrest_powers",         ///< who may detain
    "arrest_evidence",       ///< weight of evidence that a magistrate asks for before a planned arrest
    "authorisation_days",    ///< after which such an authorisation is void
    "detention_hours",       ///< longest time without a charge
    "dispersal_share",       ///< share of a gathering that must act unlawfully before all may be told to leave
    "request_hours",         ///< how long granted assistance lasts
    "request_strain",        ///< workload at which a service may ask for standing assistance
    "immediate_danger",      ///< severity at which the nearest crew of any service may act
    "federal_offence",       ///< kinds of offence that belong to federal services
    "joint_severity",        ///< severity from which a joint investigation may be asked for
    "share_intelligence",    ///< confidence from which an assessment may be shared
    "emergency_calls",       ///< unanswered calls that justify an application
    "emergency_hours",       ///< for how long the services must have been overwhelmed
    "emergency_days",        ///< after which every temporary authority ends
    "emergency_review_days", ///< until the oversight commission reports on a declaration
    "independent_harm",      ///< harm from which the commission and not the service inquires
    "inquiry_days",          ///< within which a complaint must be decided
    "leadership_findings",   ///< grave findings in four months for which the leadership answers
};

enum class PleaKind : int { Assistance, Joint, Transfer, Emergency, Count };
constexpr const char* kPleaKindNames[] = {"assistance", "joint_investigation", "transfer", "emergency"};
enum class PleaState : int { Asked, Granted, Refused, Ended, Count };
constexpr const char* kPleaStateNames[] = {"asked", "granted", "refused", "ended"};

/// One institution asks another for something under a section of an Act.
struct Plea {
    Id id = kNone;
    PleaKind kind = PleaKind::Assistance;
    PleaState state = PleaState::Asked;
    Id from = kNone, to = kNone;     ///< `to` is kNone when the government decides
    Id incident = kNone;             ///< kNone for standing assistance
    Id file = kNone, letter = kNone; ///< case; request on the Director's desk
    SimTime asked = 0, decided = 0, until = 0;
    int crews = 0; ///< sent under it
    std::string section, reason;
};
inline void io(auto& a, Plea& v) {
    a("id", v.id);
    a("k", v.kind);
    a("st", v.state);
    a("a", v.from);
    a("b", v.to);
    a("i", v.incident);
    a("f", v.file);
    a("l", v.letter);
    a("t0", v.asked);
    a("t1", v.decided);
    a("e", v.until);
    a("n", v.crews);
    a("sec", v.section);
    a("why", v.reason);
}

/// Somebody did what the law forbids, or failed to do what it demands. No view shows it before it is found.
struct Breach {
    Id id = kNone, agency = kNone, person = kNone, incident = kNone;
    SimTime t = 0, found = 0;
    std::string section, text;
};
inline void io(auto& a, Breach& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("p", v.person);
    a("i", v.incident);
    a("t", v.t);
    a("f", v.found);
    a("sec", v.section);
    a("x", v.text);
}

struct Emergency {
    Id plea = kNone;
    SimTime since = 0, until = 0, reviewed = 0;
    int calls = 0; ///< unanswered when it was declared
    int crews = 0; ///< of other services that worked under it
    bool ended = false, justified = false;
    std::string by;
};
inline void io(auto& a, Emergency& v) {
    a("p", v.plea);
    a("t", v.since);
    a("e", v.until);
    a("r", v.reviewed);
    a("n", v.calls);
    a("c", v.crews);
    a("o", v.ended);
    a("j", v.justified);
    a("by", v.by);
}

struct LawState {
    bool enabled = false;
    Rng rng;
    std::vector<Plea> pleas;
    std::vector<Breach> breaches;
    std::vector<Emergency> emergencies;
    std::vector<double> strain; ///< per agency, 0..1: calls that wait and crews that are not there, over hours
    int overwhelmed = 0;        ///< hours in a row in which the services could not answer
};
inline void io(auto& a, LawState& v) {
    a("on", v.enabled);
    a("rng", v.rng.state);
    a("pleas", v.pleas);
    a("breaches", v.breaches);
    a("emergencies", v.emergencies);
    a("strain", v.strain);
    a("over", v.overwhelmed);
}

} // namespace metro
