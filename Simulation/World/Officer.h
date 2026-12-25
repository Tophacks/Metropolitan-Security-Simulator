// SPDX-License-Identifier: Apache-2.0
// Persistent state of an individual officer. Rank, skill, integrity, fatigue and morale stay in Person; this adds the character
// behind them. World::officers runs parallel to World::people. Enumerations are stored in saves: append only.
#pragma once
#include "Core/Rng.h"
#include "World/Basics.h"

#include <array>
#include <vector>

namespace metro {

/// Upper level of the state machine: where an officer stands in the working day.
enum class DutyMode : int { OffDuty, Station, Field, Incident, Aftercare, Unavailable, Count };
constexpr const char* kDutyModeNames[] = {"off_duty", "station", "field", "incident", "aftercare", "unavailable"};

/// Lower level: what the officer is doing within that mode.
enum class Activity : int { None, Patrol, Contact, Report, Rest, Study, Peer, CheckIn, Desk, Return, Travel, Scene, Count };
constexpr const char* kActivityNames[] = {"none",      "patrol", "community_contact", "write_report",
                                          "rest",      "study",  "talk_to_colleague", "check_in",
                                          "desk_work", "return", "travel_to_scene",   "work_at_scene"};

/// How a scene is handled. Abstract styles, not real operational procedure.
enum class Approach : int { Assess, Dialogue, Procedure, Firm, Hold, Count };
constexpr const char* kApproachNames[] = {"assess", "dialogue", "procedure", "firm", "hold"};

/// The kinds of scene officers learn to tell apart.
enum class Situation : int { Assembly, Aid, Service, Conflict, Danger, Count };
constexpr const char* kSituationNames[] = {"assembly", "aid", "service", "conflict", "danger"};

enum class Trait : int { Openness, Conscientiousness, Extraversion, Agreeableness, Neuroticism, Count };
constexpr const char* kTraitNames[] = {"openness", "conscientiousness", "extraversion", "agreeableness", "neuroticism"};

enum class Craft : int { Communication, DeEscalation, Awareness, Judgement, Procedure, Count };
constexpr const char* kCraftNames[] = {"communication", "de_escalation", "awareness", "judgement", "procedure"};

enum class CareerGoal : int { Promotion, Mastery, Community, Stability, Retirement, Count };
constexpr const char* kCareerGoalNames[] = {"promotion", "mastery", "community", "stability", "retirement"};

enum class MemoryKind : int {
    SceneWell,
    SceneBadly,
    Injury,
    Commended,
    Complaint,
    Sanction,
    Supported,
    LetDown,
    Thanked,
    Rebuffed,
    Promoted,
    PassedOver,
    Mistake,
    Trained,
    Casualty,
    LifeGood,
    LifeBad,
    Cleared,
    Count
};
constexpr const char* kMemoryKindNames[] = {
    "scene_went_well", "scene_went_badly", "injured",  "commended",         "complaint_against", "sanctioned",
    "supported_by",    "let_down_by",      "thanked",  "rebuffed",          "promoted",          "passed_over",
    "own_mistake",     "trained",          "casualty", "good_news_at_home", "trouble_at_home",   "cleared"};

/// Fictional institutional rules against which conduct is measured.
enum class Rule : int { Proportionate, SeekSupport, TimelyReport, HonestReport, Diligence, Impartial, SpeakUp, Count };
constexpr const char* kRuleNames[] = {"proportionate_response", "seek_support", "timely_report", "honest_report", "diligence",
                                      "impartiality",           "speak_up"};

/// Honest mistakes come first, deliberate misconduct from kFirstMisconduct on.
enum class ConductKind : int {
    Misjudgement,
    PoorCommunication,
    IncompleteReport,
    LateReport,
    ExcessiveFirmness,
    FalseReport,
    NeglectOfDuty,
    ImproperFavour,
    UnfoundedComplaint,
    Count
};
constexpr const char* kConductKindNames[] = {"misjudgement",    "poor_communication", "incomplete_report",
                                             "late_report",     "excessive_firmness", "false_report",
                                             "neglect_of_duty", "improper_favour",    "unfounded_complaint"};
constexpr bool isMisconduct(ConductKind k) { return k >= ConductKind::ExcessiveFirmness && k < ConductKind::UnfoundedComplaint; }

enum class Sanction : int { None, Coaching, Warning, Reprimand, Suspension, Demotion, Dismissal, Count };
constexpr const char* kSanctionNames[] = {"none", "coaching", "warning", "reprimand", "suspension", "demotion", "dismissal"};

enum class MessageKind : int { CheckIn, AssistanceRequest, Handover, Debrief, Concern, Reminder, Count };
constexpr const char* kMessageKindNames[] = {"check_in", "assistance_request", "handover", "debrief", "concern", "reminder"};

constexpr size_t kDutyModeCount = idx(DutyMode::Count), kActivityCount = idx(Activity::Count),
                 kApproachCount = idx(Approach::Count), kSituationCount = idx(Situation::Count), kTraitCount = idx(Trait::Count),
                 kCraftCount = idx(Craft::Count), kRuleCount = idx(Rule::Count), kSanctionCount = idx(Sanction::Count);

constexpr size_t kOfficerMemories = 16, kOfficerRelations = 12, kPlanSteps = 3;

// --- The state machine --------------------------------------------------------------------------------------------------------

constexpr unsigned bit(auto e) { return 1u << static_cast<unsigned>(e); }

/// Whether an activity belongs to a mode.
constexpr bool allowed(DutyMode m, Activity a) {
    using A = Activity;
    constexpr unsigned inside[] = {
        bit(A::None),
        bit(A::Desk) | bit(A::Report) | bit(A::Rest) | bit(A::Study) | bit(A::Peer) | bit(A::CheckIn),
        bit(A::Patrol) | bit(A::Contact) | bit(A::Report) | bit(A::Rest) | bit(A::CheckIn) | bit(A::Return),
        bit(A::Travel) | bit(A::Scene),
        bit(A::Return) | bit(A::Report) | bit(A::Rest) | bit(A::Peer) | bit(A::CheckIn),
        bit(A::None),
    };
    return (inside[idx(m)] & bit(a)) != 0;
}
/// Whether an officer may pass from one mode to another. After an incident the way back leads through aftercare.
constexpr bool canEnter(DutyMode from, DutyMode to) {
    using M = DutyMode;
    constexpr unsigned next[] = {
        bit(M::Station) | bit(M::Unavailable),
        bit(M::Field) | bit(M::Incident) | bit(M::OffDuty) | bit(M::Unavailable),
        bit(M::Station) | bit(M::Incident) | bit(M::OffDuty) | bit(M::Unavailable),
        bit(M::Aftercare) | bit(M::OffDuty) | bit(M::Unavailable),
        bit(M::Station) | bit(M::Field) | bit(M::Incident) | bit(M::OffDuty) | bit(M::Unavailable),
        bit(M::OffDuty),
    };
    return from == to || (next[idx(from)] & bit(to)) != 0;
}

// --- State --------------------------------------------------------------------------------------------------------------------

struct Episode {
    SimTime t = 0;
    MemoryKind kind = MemoryKind::SceneWell;
    double valence = 0, salience = 0;
    Id other = kNone;    ///< a colleague, or a resident for Thanked and Rebuffed
    Id district = kNone; ///< where it happened
    int about = kNone;   ///< Situation, when it concerns a scene
};
inline void io(auto& a, Episode& v) {
    a("t", v.t);
    a("k", v.kind);
    a("v", v.valence);
    a("s", v.salience);
    a("o", v.other);
    a("d", v.district);
    a("a", v.about);
}

struct Bond {
    Id other = kNone;
    double trust = 0; ///< -1..1
    int shared = 0;   ///< occasions behind this opinion
};
inline void io(auto& a, Bond& v) {
    a("o", v.other);
    a("t", v.trust);
    a("n", v.shared);
}

/// What an officer believes about a district, which may be out of date.
struct Watch {
    double concern = 0.4;
    SimTime seen = 0;
};
inline void io(auto& a, Watch& v) {
    a("c", v.concern);
    a("t", v.seen);
}

struct ReportDuty {
    Id incident = kNone;
    SimTime due = 0;
    Id conduct = kNone; ///< own lapse at the scene that an honest report would mention
    bool returned = false, overdue = false;
};
inline void io(auto& a, ReportDuty& v) {
    a("i", v.incident);
    a("due", v.due);
    a("c", v.conduct);
    a("r", v.returned);
    a("late", v.overdue);
}

struct Officer {
    Rng rng; ///< the officer's own stream, so that one character never shifts another
    std::array<double, kTraitCount> traits{};
    std::array<double, kCraftCount> craft{};
    std::array<double, kSituationCount> practice{}; ///< familiarity with each kind of scene, 0..1
    /// Learned worth of each approach in each kind of scene, flattened by situation.
    std::array<double, kSituationCount * kApproachCount> lessons{};
    double health = 1, stress = 0.2, mood = 0; ///< mood in -1..1
    double deterrence = 0.5;                   ///< how likely the officer thinks wrongdoing is to come out
    double performance = 0.5;                  ///< supervisor's running assessment
    double ambition = 0.5, retireAge = 60;
    CareerGoal goal = CareerGoal::Stability;
    Id supervisor = kNone;

    DutyMode mode = DutyMode::OffDuty;
    Activity activity = Activity::None;
    SimTime until = 0, shiftEnds = 0;
    int chain = 0; ///< invalidates earlier decision events
    std::vector<Activity> plan;
    std::array<SimTime, kActivityCount> last{}; ///< when each activity was last completed
    std::vector<Watch> watch;
    std::vector<ReportDuty> reports;
    std::vector<Episode> memories;
    std::vector<Bond> bonds;

    int warnings = 0; ///< sanctions still on file
    SimTime warned = 0;
    Sanction pending = Sanction::None; ///< takes effect when the officer leaves the vehicle
    int scenes = 0, contacts = 0, filed = 0;

    // The last weighed choice, for explanation.
    int choice = kNone, runnerUp = kNone;
    bool choiceAtScene = false;
    double choiceWorth = 0, runnerUpWorth = 0;

    bool focus = false; ///< an important character that outside intelligence may advise
    int adviceActivity = kNone, adviceApproach = kNone;
    double adviceBias = 0;
    SimTime adviceUntil = 0;

    double trait(Trait t) const { return traits[idx(t)]; }
    double skill(Craft c) const { return craft[idx(c)]; }
};
inline void io(auto& a, Officer& v) {
    a("rng", v.rng);
    a("traits", v.traits);
    a("craft", v.craft);
    a("practice", v.practice);
    a("lessons", v.lessons);
    a("health", v.health);
    a("stress", v.stress);
    a("mood", v.mood);
    a("deter", v.deterrence);
    a("perf", v.performance);
    a("amb", v.ambition);
    a("retire", v.retireAge);
    a("goal", v.goal);
    a("sup", v.supervisor);
    a("mode", v.mode);
    a("act", v.activity);
    a("until", v.until);
    a("ends", v.shiftEnds);
    a("ch", v.chain);
    a("plan", v.plan);
    a("last", v.last);
    a("watch", v.watch);
    a("reports", v.reports);
    a("mem", v.memories);
    a("bonds", v.bonds);
    a("warn", v.warnings);
    a("warned", v.warned);
    a("pend", v.pending);
    a("scenes", v.scenes);
    a("contacts", v.contacts);
    a("filed", v.filed);
    a("cho", v.choice);
    a("run", v.runnerUp);
    a("cho_sc", v.choiceAtScene);
    a("cho_w", v.choiceWorth);
    a("run_w", v.runnerUpWorth);
    a("focus", v.focus);
    a("adv_a", v.adviceActivity);
    a("adv_s", v.adviceApproach);
    a("adv_b", v.adviceBias);
    a("adv_t", v.adviceUntil);
}

/// The human side of an incident that has officers present. Exists only while they are there.
struct Scene {
    Id incident = kNone, lead = kNone;
    double tension = 0.3, started = 0.3; ///< now, and when the first crew arrived
    double belief = 0.3, doubt = 0.3;    ///< the lead's estimate of severity and its standard deviation
    Approach approach = Approach::Assess;
    std::array<int, kApproachCount> spent{}; ///< updates spent on each approach
    int requests = 0;                        ///< extra units asked for
    SimTime asked = 0;
    Id conduct = kNone; ///< lapse by the lead at this scene
    bool escalated = false, helped = false;
};
inline void io(auto& a, Scene& v) {
    a("i", v.incident);
    a("lead", v.lead);
    a("ten", v.tension);
    a("ten0", v.started);
    a("bel", v.belief);
    a("dbt", v.doubt);
    a("app", v.approach);
    a("spent", v.spent);
    a("req", v.requests);
    a("asked", v.asked);
    a("con", v.conduct);
    a("esc", v.escalated);
    a("hlp", v.helped);
}

/// A lapse that really happened, or a complaint. The Director only ever sees the known ones.
struct Conduct {
    Id id = kNone, person = kNone, incident = kNone, investigation = kNone;
    ConductKind kind = ConductKind::Misjudgement;
    double severity = 0;
    SimTime t = 0, closed = 0;
    bool known = false, selfReported = false, upheld = false;
    Sanction sanction = Sanction::None;
};
inline void io(auto& a, Conduct& v) {
    a("id", v.id);
    a("p", v.person);
    a("i", v.incident);
    a("inv", v.investigation);
    a("k", v.kind);
    a("s", v.severity);
    a("t", v.t);
    a("t1", v.closed);
    a("known", v.known);
    a("self", v.selfReported);
    a("up", v.upheld);
    a("sanc", v.sanction);
}

struct Message {
    SimTime t = 0;
    Id from = kNone, to = kNone; ///< people; `to` is empty for the control room
    MessageKind kind = MessageKind::CheckIn;
    Id incident = kNone;
    bool understood = true;
};
inline void io(auto& a, Message& v) {
    a("t", v.t);
    a("f", v.from);
    a("to", v.to);
    a("k", v.kind);
    a("i", v.incident);
    a("ok", v.understood);
}

/// Switches for controlled comparisons. A normal city has all of them on.
struct OfficerModel {
    bool planning = true, learning = true, uncertainty = true;
    bool deliberate = true; ///< off: officers pick at random among what is allowed
};
inline void io(auto& a, OfficerModel& v) {
    a("plan", v.planning);
    a("learn", v.learning);
    a("uncert", v.uncertainty);
    a("delib", v.deliberate);
}

/// Running totals for the evaluation. Nothing in the simulation reads them.
struct OfficerStats {
    int64_t decisions = 0, searches = 0, planned = 0, interrupted = 0, refusedTransitions = 0;
    std::array<int64_t, kActivityCount> done{};
    int64_t scenes = 0, sceneChoices = 0, bestChoices = 0;
    std::array<int64_t, kApproachCount> approaches{};
    double regret = 0, firstError = 0, beliefError = 0, relief = 0; ///< sums; relief is the fall in tension per scene
    int64_t helpNeeded = 0, helpAsked = 0, helpAskedNeeded = 0;
    std::array<int64_t, kRuleCount> occasions{}, breaches{};
    int64_t messages = 0, garbled = 0, contacts = 0, contactsGood = 0, reports = 0, returned = 0;
    double reportAccuracy = 0;
    int64_t mistakes = 0, misconduct = 0, misconductKnown = 0, upheld = 0, upheldWrongly = 0, unfounded = 0;
    std::array<int64_t, kSanctionCount> sanctions{};
};
inline void io(auto& a, OfficerStats& v) {
    a("decisions", v.decisions);
    a("searches", v.searches);
    a("planned", v.planned);
    a("interrupted", v.interrupted);
    a("refused_transitions", v.refusedTransitions);
    a("done", v.done);
    a("scenes", v.scenes);
    a("scene_choices", v.sceneChoices);
    a("best_choices", v.bestChoices);
    a("approaches", v.approaches);
    a("regret", v.regret);
    a("first_error", v.firstError);
    a("belief_error", v.beliefError);
    a("relief", v.relief);
    a("help_needed", v.helpNeeded);
    a("help_asked", v.helpAsked);
    a("help_asked_needed", v.helpAskedNeeded);
    a("occasions", v.occasions);
    a("breaches", v.breaches);
    a("messages", v.messages);
    a("garbled", v.garbled);
    a("contacts", v.contacts);
    a("contacts_good", v.contactsGood);
    a("reports", v.reports);
    a("returned", v.returned);
    a("report_accuracy", v.reportAccuracy);
    a("mistakes", v.mistakes);
    a("misconduct", v.misconduct);
    a("misconduct_known", v.misconductKnown);
    a("upheld", v.upheld);
    a("upheld_wrongly", v.upheldWrongly);
    a("unfounded", v.unfounded);
    a("sanctions", v.sanctions);
}
inline void io(auto& a, Rng& v) { a("state", v.state); }

} // namespace metro
