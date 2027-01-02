// SPDX-License-Identifier: Apache-2.0
// State of the security establishment: senior officials' professional profiles, leadership searches, specialist divisions, the
// equipment registry, procurement, contacts, complaints and scorecards. It is stored as one field of World with its own schema
// number. Data about a person, official, vehicle or agency lives in side tables indexed by the core's id, so the core's structs
// do not change.
#pragma once
#include "Core/Json.h"
#include "Core/Rng.h"
#include "World/Enums.h"

#include <algorithm>
#include <array>
#include <type_traits>

namespace metro {
using Id = int32_t;
using SimTime = int64_t;
} // namespace metro

namespace metro::est {

constexpr int kSchema = 1;
constexpr Id kNo = -1;

// Values are stored in saves: append only, never reorder.
enum class Attribute : int {
    Operational,
    Strategy,
    Finance,
    Leadership,
    Crisis,
    Integrity,
    Adaptability,
    Stability,
    Communication,
    Community,
    Politics,
    Risk,
    Loyalty,
    Ambition,
    Count
};
constexpr const char* kAttributeNames[] = {"operational_competence", "strategic_judgment",  "financial_management",
                                           "leadership_ability",     "crisis_management",   "integrity",
                                           "adaptability",           "emotional_stability", "communication",
                                           "community_relations",    "political_awareness", "risk_tolerance",
                                           "institutional_loyalty",  "personal_ambition"};
constexpr int kAttributes = static_cast<int>(Attribute::Count);
constexpr int kCompetences = 11; ///< the first eleven are abilities; the last three are dispositions, neither good nor bad

enum class Philosophy : int { Steward, Expansionist, Guardian, Reformer, Traditionalist, Operator, Count };
constexpr const char* kPhilosophyNames[] = {"steward",  "expansionist",   "community_guardian",
                                            "reformer", "traditionalist", "operator"};
constexpr int kPhilosophies = static_cast<int>(Philosophy::Count);

enum class DivisionKind : int {
    GeneralPatrol,
    Traffic,
    Investigations,
    EmergencyResponse,
    PublicOrder,
    Negotiation,
    Canine,
    AirSupport,
    Marine,
    HazardDisposal,
    SearchRescue,
    Cybercrime,
    FinancialCrime,
    OrganisedCrime,
    Forensics,
    Protection,
    ProfessionalStandards,
    TrainingRecruitment,
    TacticalMedical, ///< from here on: only in cities with written law, see Establishment::modern
    ArmouredRescue,
    TechnicalSupport,
    Count
};
constexpr const char* kDivisionNames[] = {"general_patrol",
                                          "traffic_enforcement",
                                          "criminal_investigations",
                                          "emergency_response",
                                          "public_order",
                                          "crisis_negotiation",
                                          "k9",
                                          "air_support",
                                          "marine_operations",
                                          "explosive_ordnance_disposal",
                                          "search_and_rescue",
                                          "cybercrime",
                                          "financial_crime",
                                          "organised_crime",
                                          "forensic_services",
                                          "protective_services",
                                          "professional_standards",
                                          "training_and_recruitment",
                                          "tactical_medical",
                                          "armoured_rescue",
                                          "technical_support"};
constexpr int kFirstDivisionKinds = static_cast<int>(DivisionKind::TacticalMedical);
constexpr int kDivisionKinds = static_cast<int>(DivisionKind::Count);

enum class Category : int {
    Sidearm,
    PatrolRifle,
    Carbine,
    PrecisionRifle,
    Shotgun,
    ConductedDevice,
    Baton,
    IrritantSpray,
    BodyArmour,
    SpecialistArmour,
    Helmet,
    Shield,
    EyeProtection,
    Respirator,
    Radio,
    BodyCamera,
    Restraints,
    Flashlight,
    MedicalKit,
    Binoculars,
    RescueSet,
    HazardRobot,
    CommsSet,
    LessLethalLauncher, ///< from here on: only in cities with written law
    ObservationDrone,
    InspectionRobot,
    Headset,
    TraumaKit,
    HelmetOptic,
    Count
};
constexpr const char* kCategoryNames[] = {"service_pistol",
                                          "patrol_rifle",
                                          "tactical_carbine",
                                          "precision_rifle",
                                          "shotgun",
                                          "conducted_energy_device",
                                          "baton",
                                          "irritant_spray",
                                          "body_armour",
                                          "specialist_armour",
                                          "protective_helmet",
                                          "protective_shield",
                                          "eye_protection",
                                          "respiratory_protection",
                                          "radio",
                                          "body_camera",
                                          "handcuffs",
                                          "flashlight",
                                          "medical_kit",
                                          "binoculars",
                                          "rescue_equipment",
                                          "hazard_robot",
                                          "communications_set",
                                          "less_lethal_launcher",
                                          "observation_drone",
                                          "inspection_robot",
                                          "communication_headset",
                                          "trauma_kit",
                                          "helmet_optic"};
constexpr int kCategories = static_cast<int>(Category::Count);

/// The twelve dimensions on which an agency and its chief are judged. All run from 0 to 1.
enum class Measure : int {
    Confidence,
    Morale,
    Retention,
    BudgetUse,
    Training,
    Availability,
    Outcomes,
    Conduct,
    CivilianSafety,
    Equipment,
    Cooperation,
    Stability,
    Count
};
constexpr const char* kMeasureNames[] = {"public_confidence",   "personnel_morale",        "recruitment_and_retention",
                                         "budget_utilisation",  "training_effectiveness",  "operational_availability",
                                         "incident_outcomes",   "professional_conduct",    "civilian_safety",
                                         "equipment_readiness", "interagency_cooperation", "organisational_stability"};
constexpr int kMeasures = static_cast<int>(Measure::Count);
using Scores = std::array<double, kMeasures>;

enum class Plan : int {
    HoldCourse,
    CreateDivision,
    DissolveDivision,
    ExpandDivision,
    ReduceDivision,
    ReplaceCommander,
    ReplaceDeputy,
    RecruitmentDrive,
    RaiseTraining,
    LowerTraining,
    FundMaintenance,
    FundEquipment,
    FundWelfare,
    CutCosts,
    IntegrityAudit,
    MentorSuccessor,
    BuildCooperation,
    RecommendPolicy,
    SpecialistEquipment,
    Count
};
constexpr const char* kPlanNames[] = {"hold_course",
                                      "create_division",
                                      "dissolve_division",
                                      "expand_division",
                                      "reduce_division",
                                      "replace_commander",
                                      "replace_deputy",
                                      "recruitment_drive",
                                      "raise_training_standard",
                                      "lower_training_standard",
                                      "fund_maintenance",
                                      "fund_equipment",
                                      "fund_welfare",
                                      "cut_costs",
                                      "integrity_audit",
                                      "mentor_successor",
                                      "build_cooperation",
                                      "recommend_policy",
                                      "specialist_equipment"};
constexpr int kPlans = static_cast<int>(Plan::Count);

enum class Account : int { Equipment, Maintenance, Training, Welfare, Count };
constexpr const char* kAccountNames[] = {"equipment", "maintenance", "training", "welfare"};
constexpr int kAccounts = static_cast<int>(Account::Count);

enum class DivisionStatus : int { Forming, Active, Dissolved, Count };
constexpr const char* kDivisionStatusNames[] = {"forming", "active", "dissolved"};
enum class ItemStatus : int { InService, Stored, Workshop, Missing, Retired, Count };
constexpr const char* kItemStatusNames[] = {"in_service", "stored", "workshop", "missing", "retired"};
enum class OrderStatus : int { Proposed, Ordered, Delayed, Delivered, Refused, Failed, Count };
constexpr const char* kOrderStatusNames[] = {"proposed", "ordered", "delayed", "delivered", "refused", "failed"};
enum class ConcernKind : int { PolicyObjection, LegalObjection, BudgetConcern, PolicyAdvice, Reassignment, Count };
constexpr const char* kConcernKindNames[] = {"policy_objection", "legal_objection", "budget_concern", "policy_recommendation",
                                             "reassignment_request"};
enum class CaseStage : int { Lodged, Screened, Review, Hearing, Closed, Count };
constexpr const char* kCaseStageNames[] = {"lodged", "screened", "administrative_review", "disciplinary_hearing", "closed"};
enum class EvidenceKind : int { Interview, Reference, Assessment, Record, Count };
constexpr const char* kEvidenceKindNames[] = {"interview", "reference", "assessment", "record"};

/// One purchasable model. All figures are fictional game parameters, not specifications of real products.
struct ItemModel {
    std::string key, name, maker;
    Category category = Category::Radio;
    double cost = 1000, upkeep = 80; ///< to buy, and per year to maintain
    double weight = 1;               ///< carrying load in game units
    double durability = 6;           ///< years of normal use before it is worn out
    double training = 0;             ///< qualification needed, 0..1
    int authorisation = 0;           ///< 0 every member, 1 trained members, 2 specialist divisions only
    double quality = 0.5;            ///< how well it does its job, 0..1
    std::string asset;               ///< visual asset in CityAssets
};
inline void io(auto& a, ItemModel& v) {
    a("key", v.key);
    a("name", v.name);
    a("maker", v.maker);
    a("category", v.category);
    a("cost", v.cost);
    a("upkeep", v.upkeep);
    a("weight", v.weight);
    a("durability", v.durability);
    a("training", v.training);
    a("authorisation", v.authorisation);
    a("quality", v.quality);
    a("asset", v.asset);
}

struct Supplier {
    std::string name;
    double price = 1, reliability = 0.9, leadDays = 40;
    bool solvent = true;
    int delivered = 0, late = 0, failed = 0;
};
inline void io(auto& a, Supplier& v) {
    a("name", v.name);
    a("price", v.price);
    a("reliability", v.reliability);
    a("lead_days", v.leadDays);
    a("solvent", v.solvent);
    a("delivered", v.delivered);
    a("late", v.late);
    a("failed", v.failed);
}

struct Discipline {
    std::string text;
    bool disclosed = true;
};
inline void io(auto& a, Discipline& v) {
    a("text", v.text);
    a("disclosed", v.disclosed);
}

/// The professional half of a senior official. Index in State::profiles equals the official's id.
struct Profile {
    double operational = 0.5, strategy = 0.5, finance = 0.5, adaptability = 0.5, stability = 0.5, community = 0.5, politics = 0.5,
           risk = 0.5, ambition = 0.5;
    Philosophy philosophy = Philosophy::Steward;
    double candour = 0.7; ///< how honestly the person describes themselves
    std::string origin, proposal, aspiration;
    std::vector<std::string> education, employment;
    std::vector<Discipline> discipline;
    double salary = 150000;
    Id mentor = kNo;
    std::array<double, kPlans> learned{}; ///< what experience taught about each kind of plan, -0.3..0.3
    int overruled = 0;                    ///< concerns the Director has rejected
    double grievance = 0;                 ///< 0..1, accumulates and fades over months
};
inline void io(auto& a, Profile& v) {
    a("oper", v.operational);
    a("strat", v.strategy);
    a("fin", v.finance);
    a("adapt", v.adaptability);
    a("stab", v.stability);
    a("commu", v.community);
    a("pol", v.politics);
    a("risk", v.risk);
    a("amb", v.ambition);
    a("phil", v.philosophy);
    a("candour", v.candour);
    a("origin", v.origin);
    a("proposal", v.proposal);
    a("aspiration", v.aspiration);
    a("education", v.education);
    a("employment", v.employment);
    a("discipline", v.discipline);
    a("salary", v.salary);
    a("mentor", v.mentor);
    a("learned", v.learned);
    a("overruled", v.overruled);
    a("grievance", v.grievance);
}

/// Something learned about a candidate. Only `text` and the broad `band` are ever shown.
struct Evidence {
    EvidenceKind kind = EvidenceKind::Interview;
    Attribute topic = Attribute::Leadership;
    double estimate = 0.5; ///< what the source suggests, already distorted
    double spread = 0.15;
    std::string source, text;
    SimTime t = 0;
};
inline void io(auto& a, Evidence& v) {
    a("k", v.kind);
    a("topic", v.topic);
    a("est", v.estimate);
    a("spread", v.spread);
    a("source", v.source);
    a("text", v.text);
    a("t", v.t);
}
struct Candidacy {
    Id official = kNo;
    std::string source;
    std::vector<Evidence> evidence;
    bool withdrawn = false;
};
inline void io(auto& a, Candidacy& v) {
    a("o", v.official);
    a("source", v.source);
    a("evidence", v.evidence);
    a("withdrawn", v.withdrawn);
}
struct Search {
    Id id = kNo, agency = kNo, appointed = kNo;
    SimTime opened = 0, closed = 0;
    bool open = true;
    std::vector<Candidacy> candidates;
};
inline void io(auto& a, Search& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("appointed", v.appointed);
    a("t0", v.opened);
    a("t1", v.closed);
    a("open", v.open);
    a("cand", v.candidates);
}

struct Division {
    Id id = kNo, agency = kNo, commander = kNo, supervisor = kNo; ///< commander is an official, supervisor a person
    DivisionKind kind = DivisionKind::GeneralPatrol;
    DivisionStatus status = DivisionStatus::Forming;
    std::string name;
    SimTime founded = 0, ready = 0, dissolved = 0, inspected = 0;
    int establishment = 4; ///< posts
    double readiness = 0.3, training = 0.3, equipment = 0.3;
    std::vector<Id> members, vehicles;
    int calls = 0, successes = 0, failures = 0, commanders = 0;
    std::string focus;                ///< what the commander works on this week
    std::vector<std::string> history; ///< most recent entries
};
inline void io(auto& a, Division& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("cmd", v.commander);
    a("sup", v.supervisor);
    a("k", v.kind);
    a("st", v.status);
    a("name", v.name);
    a("t0", v.founded);
    a("t1", v.ready);
    a("t2", v.dissolved);
    a("insp", v.inspected);
    a("posts", v.establishment);
    a("ready", v.readiness);
    a("train", v.training);
    a("kit", v.equipment);
    a("members", v.members);
    a("veh", v.vehicles);
    a("calls", v.calls);
    a("ok", v.successes);
    a("fail", v.failures);
    a("cmds", v.commanders);
    a("focus", v.focus);
    a("hist", v.history);
}

/// Index in State::people equals the person's id.
struct Member {
    Id division = kNo;
    double qualification = 0.3; ///< for the work of the present division
    double health = 1;
    double kit = 0.5; ///< completeness and condition of issued equipment, refreshed weekly
    int injuries = 0, contacts = 0;
    std::vector<Id> items;
};
inline void io(auto& a, Member& v) {
    a("d", v.division);
    a("q", v.qualification);
    a("h", v.health);
    a("k", v.kit);
    a("inj", v.injuries);
    a("con", v.contacts);
    a("it", v.items);
}

struct Item {
    int model = 0;
    Id agency = kNo, division = kNo, person = kNo, building = kNo;
    ItemStatus status = ItemStatus::Stored;
    double condition = 1;
    SimTime acquired = 0, inspected = 0;
    Id replaces = kNo; ///< the item whose place it took
    std::vector<std::string> history;
};
inline void io(auto& a, Item& v) {
    a("m", v.model);
    a("a", v.agency);
    a("d", v.division);
    a("p", v.person);
    a("b", v.building);
    a("s", v.status);
    a("c", v.condition);
    a("t", v.acquired);
    a("i", v.inspected);
    a("r", v.replaces);
    a("h", v.history);
}

struct Order {
    Id id = kNo, agency = kNo, division = kNo, proposer = kNo, approver = kNo; ///< proposer and approver are officials
    int model = 0, supplier = 0, quantity = 0, received = 0;
    double unitPrice = 0, paid = 0;
    OrderStatus status = OrderStatus::Proposed;
    SimTime proposed = 0, due = 0, closed = 0;
    int delays = 0;
    std::string reason, note;
};
inline void io(auto& a, Order& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("div", v.division);
    a("by", v.proposer);
    a("ok", v.approver);
    a("m", v.model);
    a("s", v.supplier);
    a("n", v.quantity);
    a("got", v.received);
    a("price", v.unitPrice);
    a("paid", v.paid);
    a("st", v.status);
    a("t0", v.proposed);
    a("due", v.due);
    a("t1", v.closed);
    a("late", v.delays);
    a("why", v.reason);
    a("note", v.note);
}

struct Decision {
    SimTime t = 0;
    Id agency = kNo, official = kNo;
    Plan plan = Plan::HoldCourse;
    std::string text, why;
    double before = 0, after = 0, expected = 0; ///< the official's own index of how the agency is doing
    bool reviewed = false;
};
inline void io(auto& a, Decision& v) {
    a("t", v.t);
    a("ag", v.agency);
    a("o", v.official);
    a("p", v.plan);
    a("text", v.text);
    a("why", v.why);
    a("b", v.before);
    a("a", v.after);
    a("e", v.expected);
    a("r", v.reviewed);
}

struct Concern {
    Id id = kNo, agency = kNo, official = kNo;
    ConcernKind kind = ConcernKind::PolicyObjection;
    int policy = -1;
    double suggested = 0;
    SimTime t = 0;
    bool open = true;
    std::string text, outcome;
};
inline void io(auto& a, Concern& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("o", v.official);
    a("k", v.kind);
    a("p", v.policy);
    a("x", v.suggested);
    a("t", v.t);
    a("open", v.open);
    a("text", v.text);
    a("out", v.outcome);
}

/// A physical contact between an officer and a hostile subject, in abstract terms.
struct Encounter {
    int64_t seq = 0;
    SimTime t = 0;
    Id incident = kNo, unit = kNo, person = kNo, item = kNo;
    std::string tool;                            ///< category of the equipment used, or "none"
    double harm = 0, absorbed = 0, x = 0, y = 0; ///< harm to the officer after protection, and what protection took
    bool subjectHurt = false, treated = false;
    std::string text;
};
inline void io(auto& a, Encounter& v) {
    a("seq", v.seq);
    a("t", v.t);
    a("inc", v.incident);
    a("u", v.unit);
    a("p", v.person);
    a("i", v.item);
    a("tool", v.tool);
    a("harm", v.harm);
    a("abs", v.absorbed);
    a("x", v.x);
    a("y", v.y);
    a("sub", v.subjectHurt);
    a("aid", v.treated);
    a("text", v.text);
}

/// A complaint or loss that goes through screening, review and, if serious, a hearing.
struct Case {
    int similar = 0; ///< further complaints about the same thing, handled together
    Id id = kNo, agency = kNo, person = kNo, reviewer = kNo, item = kNo; ///< reviewer kNo is the independent commission
    std::string kind, text, outcome;
    CaseStage stage = CaseStage::Lodged;
    double severity = 0.3, merit = 0.5;
    SimTime opened = 0, next = 0, closed = 0;
    bool upheld = false;
};
inline void io(auto& a, Case& v) {
    a("similar", v.similar);
    a("id", v.id);
    a("ag", v.agency);
    a("p", v.person);
    a("rev", v.reviewer);
    a("item", v.item);
    a("k", v.kind);
    a("text", v.text);
    a("out", v.outcome);
    a("st", v.stage);
    a("sev", v.severity);
    a("merit", v.merit);
    a("t0", v.opened);
    a("next", v.next);
    a("t1", v.closed);
    a("up", v.upheld);
}

struct Tenure {
    Id official = kNo;
    SimTime from = 0, to = -1;
    bool acting = false;
    std::string why;
    Scores start{}, end{};
};
inline void io(auto& a, Tenure& v) {
    a("o", v.official);
    a("t0", v.from);
    a("t1", v.to);
    a("acting", v.acting);
    a("why", v.why);
    a("s0", v.start);
    a("s1", v.end);
}
struct Review {
    SimTime t = 0;
    Id chief = kNo;
    Scores scores{};
    std::string finding;
};
inline void io(auto& a, Review& v) {
    a("t", v.t);
    a("chief", v.chief);
    a("s", v.scores);
    a("f", v.finding);
}

/// Index in State::agencies equals the agency's id.
struct Institution {
    bool armed = false;
    double stability = 0.7;
    std::array<double, kPhilosophies> ethos{};   ///< how much each way of working is ingrained; sums to 1
    std::array<double, kAccounts> split{};       ///< share of discretionary money for each account
    std::array<double, kAccounts> funds{};       ///< money waiting in each account
    std::array<double, kAccounts> spent{};       ///< since the start
    std::array<double, kDivisionKinds> demand{}; ///< recent call volume for each specialism, decaying
    double trainingStandard = 0.5;
    int recruitFocus = -1; ///< division kind new members go to first, or -1
    int recruitPush = 0;   ///< months a recruitment drive still lasts
    Id successor = kNo;    ///< official being prepared to take over
    int goal = -1;         ///< plan the chief is saving for
    int goalDetail = 0, goalMonths = 0;
    double overheads = 0, turnover = 0,
           losses = 0;   ///< since the start: division running costs, leadership changes, lost equipment
    double shortage = 0; ///< share of required equipment that is missing
    double casualties = 0, harm = 0, sustained = 0, lateDays = 0; ///< decaying counters behind the scores
    Scores scores{};
    std::vector<Scores> months;
    std::vector<Tenure> chiefs;
    std::vector<Review> reviews;
};
inline void io(auto& a, Institution& v) {
    a("armed", v.armed);
    a("stab", v.stability);
    a("ethos", v.ethos);
    a("split", v.split);
    a("funds", v.funds);
    a("spent", v.spent);
    std::array<double, kFirstDivisionKinds> first{}; // kinds that came later are written only where they exist
    std::array<double, kDivisionKinds - kFirstDivisionKinds> later{};
    std::copy_n(v.demand.begin(), first.size(), first.begin());
    std::copy_n(v.demand.begin() + kFirstDivisionKinds, later.size(), later.begin());
    a("demand", first);
    if (std::remove_cvref_t<decltype(a)>::kReading || later != decltype(later){}) a("demand_later", later);
    std::copy_n(first.begin(), first.size(), v.demand.begin());
    std::copy_n(later.begin(), later.size(), v.demand.begin() + kFirstDivisionKinds);
    a("standard", v.trainingStandard);
    a("focus", v.recruitFocus);
    a("push", v.recruitPush);
    a("successor", v.successor);
    a("goal", v.goal);
    a("goal_d", v.goalDetail);
    a("goal_m", v.goalMonths);
    a("overheads", v.overheads);
    a("turnover", v.turnover);
    a("losses", v.losses);
    a("shortage", v.shortage);
    a("cas", v.casualties);
    a("harm", v.harm);
    a("sustained", v.sustained);
    a("late", v.lateDays);
    a("scores", v.scores);
    a("months", v.months);
    a("chiefs", v.chiefs);
    a("reviews", v.reviews);
}

struct State {
    int schema = 0; ///< 0: a save from before the establishment existed; it is founded on load
    Rng people{}, plans{}, supply{}, contact{};
    std::vector<ItemModel> models;
    std::vector<Supplier> suppliers;
    std::vector<Profile> profiles;
    std::vector<Institution> agencies;
    std::vector<Division> divisions;
    std::vector<Member> members;
    std::vector<Id> vehicleDivision;
    std::vector<Item> items;
    std::vector<Order> orders;
    std::vector<Search> searches;
    std::vector<Decision> decisions;
    std::vector<Concern> concerns;
    std::vector<Encounter> encounters;
    std::vector<Case> cases;
    int64_t encounterSeq = 0;
};
/// Existing invoices must be reserved before releasing cash or approving additional orders.
inline double equipmentCommitments(const State& state, Id agency) {
    double total = 0;
    for (const auto& order : state.orders)
        if (order.agency == agency && (order.status == OrderStatus::Ordered || order.status == OrderStatus::Delayed))
            total += std::max(0.0, order.unitPrice * order.quantity - order.paid);
    return total;
}
inline void io(auto& a, State& v) {
    a("schema", v.schema);
    a("rng_people", v.people.state);
    a("rng_plans", v.plans.state);
    a("rng_supply", v.supply.state);
    a("rng_contact", v.contact.state);
    a("models", v.models);
    a("suppliers", v.suppliers);
    a("profiles", v.profiles);
    a("agencies", v.agencies);
    a("divisions", v.divisions);
    a("members", v.members);
    a("vehicle_division", v.vehicleDivision);
    a("items", v.items);
    a("orders", v.orders);
    a("searches", v.searches);
    a("decisions", v.decisions);
    a("concerns", v.concerns);
    a("encounters", v.encounters);
    a("cases", v.cases);
    a("encounter_seq", v.encounterSeq);
}

} // namespace metro::est
