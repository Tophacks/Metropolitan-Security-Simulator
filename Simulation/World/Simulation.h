// SPDX-License-Identifier: Apache-2.0
// The simulation: advances World by processing events in (time, sequence) order. Each group of methods is implemented in the
// folder of its subsystem. Nothing here depends on rendering, wall-clock time or Unreal Engine.
#pragma once
#include "Physics/Fracture.h"
#include "World/World.h"

namespace metro {

class CognitionProvider;
namespace est {
class Establishment;
}

/// Element access by entity id.
template <class V> auto& at(V& v, Id i) { return v[static_cast<size_t>(i)]; }
/// Moves an opinion in 0..1 by `change`. The closer it already is to an extreme, the less it moves.
constexpr double sway(double opinion, double change) {
    return clamp01(opinion + change * (change < 0 ? opinion : 1 - opinion) * 2);
}
template <class V> Id sizeOf(const V& v) { return static_cast<Id>(v.size()); }

class Simulation {
  public:
    World w;

    // --- World/ -------------------------------------------------------------------------------------------------------------
    /// Builds a new world. Returns an empty string, or a description of what is wrong with the scenario. Without `officers` the
    /// city follows the rules of version 1 saves.
    std::string create(const Scenario& scenario, uint64_t seed, bool officers = true);
    /// Builds a world again from the scenario, seed and command log of another one.
    std::string rebuild(const World& from);
    std::string save() const;
    std::string load(const std::string& text);
    /// Hash of the complete state. Two runs are identical exactly when their hashes are.
    uint64_t stateHash() const { return fnv1a(save()); }
    /// Processes every event up to and including `t`. Splitting a span into smaller calls never changes the result.
    void advanceTo(SimTime t);
    void advance(SimTime dt) { advanceTo(w.now + dt); }
    /// Applies and records an outside decision at the current time. Returns an empty string, or why it was refused.
    std::string apply(Command c);

    // --- Transportation/ ----------------------------------------------------------------------------------------------------
    std::vector<Id> findPath(Id from, Id to, bool water, bool emergency) const;
    double pathSeconds(const std::vector<Id>& path, bool emergency) const;
    double edgeSeconds(const Edge& e) const;
    void closeEdge(Id edge);
    void openEdge(Id edge);
    /// Position of a mover at the current time, interpolated along its edge.
    void moverPosition(const Mover& m, double& x, double& y, double& heading) const;

    // --- Institutions/ ------------------------------------------------------------------------------------------------------
    /// Ranks the agencies competent for an incident, best first. Scores within 0.5 of each other mean contested jurisdiction.
    struct Claim {
        Id agency = kNone;
        double score = 0;
        bool primary = false;
    };
    std::vector<Claim> jurisdictionFor(const Incident& inc) const;
    const Official* chief(const Agency& ag) const;
    Official* chief(const Agency& ag);
    int headcount(const Agency& ag) const;
    int vehiclesReady(const Agency& ag) const;
    /// The appointed post of a member, or null.
    const Position* postOf(const Person& p) const;
    /// Whether a post takes the member off the duty roster. In small agencies, division and district commanders still work
    /// shifts.
    bool holdsPost(const Person& p) const;
    int staffTarget(const Agency& ag, Branch branch) const; ///< members the branch should have
    int branchStrength(const Agency& ag, Branch branch) const;
    /// How well the present leaders run a branch, 0..1. Agency::command follows this over months.
    double commandTarget(const Agency& ag, Branch branch) const;
    double commandMean(const Agency& ag) const;

    // --- Events/ ------------------------------------------------------------------------------------------------------------
    Id typeIndex(const std::string& key) const;
    double hazard(const IncidentTypeDef& def, const District& d) const; ///< expected incidents per day in this district now
    Id createIncident(Id type, Id district, double severity, Id parent = kNone, Id edge = kNone, Id building = kNone);

    // --- Recovery/ ----------------------------------------------------------------------------------------------------------
    /// Records damage of a given severity. `cell` is the component where it began; without one the simulation picks a likely
    /// place. Returns the record that now holds it, which may be an earlier one that nobody has surveyed yet, or kNone.
    Id addDamage(TargetKind kind, Id target, double severity, Id incident, DamageCause cause = DamageCause::Impact,
                 int cell = kNone);
    /// The same for a blow measured by a physics engine: the target's material decides what the impulse breaks.
    Id addImpact(TargetKind kind, Id target, double impulse, int cell);
    int cellsOf(TargetKind kind, Id target) const; ///< number of components, or 0 when the target cannot be damaged
    physics::Facade facade(const Building& b) const { return physics::facadeOf(b.width, b.depth, b.floors); }
    physics::Material materialOf(TargetKind kind, Id target) const;
    Id streetInFront(const Building& b) const;

    // --- Intelligence/ ------------------------------------------------------------------------------------------------------
    /// Whether officers are individual characters in this city.
    bool minds() const { return w.individualOfficers; }
    const Officer& officer(Id person) const { return w.officers[static_cast<size_t>(person)]; }
    double trustIn(const Officer& o, Id other) const;
    Situation situationOf(const Incident& inc) const;

    /// Optional richer model for senior officials and focused officers. Its influence is bounded; see Intelligence/Cognition.h.
    const CognitionProvider* cognition = nullptr;

  private:
    friend class est::Establishment; ///< Establishment/: officials, divisions, equipment and accountability

    // World
    Rng& rng(Stream s) { return w.rng[static_cast<size_t>(s)]; }
    void schedule(SimTime t, EventType type, Id a = kNone, Id b = kNone);
    void process(const Event& e);
    void log(LogCategory c, int level, std::string text, Id agency = kNone, Id incident = kNone);
    void buildMap();
    void hourTick();
    void dayTick();
    void monthTick();

    // Transportation
    Id startMover(MoverKind kind, Id owner, Id from, Id to, TravelMode mode, double speedFactor, bool water, bool emergency,
                  SimTime delay = 0);
    void enterEdge(Id mover, SimTime delay = 0);
    void leaveEdge(Mover& m);
    void moverStep(Id mover, int generation);
    void stopMover(Id mover);
    void moverArrived(Id mover);
    void createServices();
    void serviceNext(MoverKind kind, Id index);
    void trafficDay();

    // Population
    void createCivilians();
    void civilianNext(Id civilian, int chain);
    void planCivilian(Id civilian, SimTime delay);
    void civilianArrived(Id civilian);
    void civilianTravel(Civilian& c, Id building, CivilianState then);
    void civilianEnter(Civilian& c, Id building);
    void civilianLeave(Civilian& c);
    void civilianRecovered(Id civilian);
    void injureCivilians(Incident& inc, int count);
    void reactToIncident(Incident& inc);
    std::string makeName(Rng& r);

    // Institutions
    void createAgencies();
    void organise(Agency& ag, const AgencyDef& def);
    void assignBranches(Agency& ag);
    Branch mainBranch(const Agency& ag) const;
    double commandOf(const Agency& ag, Branch b) const { return ag.command[idx(b)]; }
    double leadershipOf(const Position& p, Branch b) const;
    void commandDay(Agency& ag);
    static void widenOldSave(Json& root);
    void adoptOrganisation();
    bool willing(const Person& p, bool overtime) const; ///< and fit, to work the shift that is starting
    void leaveService(Person& p);
    int rankAt(const Agency& ag, double quantile) const;
    double supervision(const Agency& ag) const;
    double trainingIndex(const Agency& ag) const;
    double review(Agency& ag, Person& p, double supervisorCare);
    void endProbation(Agency& ag, Person& p, double supervisorCare);
    void graduate(Person& p);
    void departures(Agency& ag);
    void promotions(Agency& ag);
    void transfers(Agency& ag);
    void recruit(Agency& ag);
    void balanceRoster(Agency& ag);
    struct PolicyCosts {
        double training = 0, welfare = 0, equipment = 0;
    };
    PolicyCosts policyCosts(const Agency& ag) const; ///< what the policies in force cost in a month
    double policySpending(const Agency& ag) const;   ///< the part of it that is paid
    void runningCosts(Agency& ag);
    SimTime endOfShift(SimTime t) const;
    Id homeNode(const Vehicle& v) const;
    void serviceFleet(Agency& ag);
    void callBack(Agency& ag, std::vector<Id>& crew);
    void deskShift(Agency& ag, const std::vector<Id>& staff, int crews);
    void setDuty(Unit& u, Duty duty);
    bool dutyDone(Unit& u);
    void nextDuty(Unit& u);
    void planWork(const Unit& u, int least, int most);
    void meetCommunity(const Unit& u);
    void leaveCrew(Id person);
    Id createPerson(Agency& ag, double age, double experience, int rank);
    Id createVehicle(Agency& ag, VehicleKind kind);
    void shiftChange();
    void standDown(Id unit);
    void patrolNext(Id unit, int chain);
    void planPatrol(Id unit, int minMinutes, int maxMinutes);
    void unitArrived(Id unit);
    void personRecovered(Id person);
    void releaseUnit(Id unit);
    void sendUnit(Id unit, Id node, UnitStatus status);
    void personnelDay(Agency& ag);
    void personnelMonth(Agency& ag);
    void agencyMonth(Agency& ag);
    void policyDay(Agency& ag);
    void requestsDay();
    void resolveRequest(Request& r, bool approve, const std::string& by);
    std::string startReform(Agency& ag, Reform kind);
    double effectOf(const Agency& ag, Policy p) const { return ag.effective[idx(p)]; }
    bool reformed(const Agency& ag, Reform r) const;

    // Intelligence
    void createOfficials();
    Id createOfficial(Agency& ag, Id person);
    void officialsDay();
    Id standIn(const Agency& ag, int position) const;
    void fillPosts(Agency& ag);
    void commanderDecision(Agency& ag);
    void remember(Official& o, const std::string& kind, double valence, double salience);
    void appoint(Agency& ag, int position, Id official, bool acting);
    void vacate(Agency& ag, int position, const std::string& why);

    // Officers: character (OfficerCharacter.cpp)
    Officer& mind(Id person) { return w.officers[static_cast<size_t>(person)]; }
    void enableOfficers();
    void createOfficer(Id person);
    void assignSupervisors(const Agency& ag);
    void remember(Id person, MemoryKind kind, double valence, double salience, Id other = kNone, Id district = kNone,
                  int about = kNone);
    double recall(const Officer& o, Situation s) const;
    void bond(Id person, Id other, double change);
    void officersDay();
    void officerMonth(Agency& ag);
    bool wantsToRetire(const Person& p) const;
    bool wantsPromotion(const Person& p) const;
    double promotionMerit(const Person& p, const Agency& ag) const;

    // Officers: routine duty (OfficerDuty.cpp)
    bool enter(Id person, DutyMode mode, Activity activity);
    void shiftStart(Id person);
    void shiftEnd(Id person);
    void officerNext(Id person, int chain);
    void leadNext(Unit& u);
    void leadWork(const Unit& u, Activity a, int minutes);
    bool staysToWrite(const Person& p) const;
    void think(Id person, SimTime delay);
    Activity decide(Id person, bool home, bool mobile);
    void finishActivity(Id person);
    Id choosePatrol(Id person, const Unit& u);
    void contactResident(Id person);
    void talkToColleague(Id person);
    void checkIn(Id person);
    bool send(MessageKind kind, Id from, Id to, Id incident = kNone);

    // Officers: scenes and reports (OfficerScenes.cpp)
    Scene* sceneOf(Id incident);
    void crewSent(const Unit& u);
    void joinIncident(Id person, bool onScene);
    void crewArrived(Id unit);
    void crewReleased(const Unit& u);
    double sceneUpdate(Incident& inc);
    void chooseApproach(Scene& s, const Incident& inc, double capacity);
    void sceneClosed(const Incident& inc, bool good);
    void fileReport(Id person);

    // Officers: accountability (Events/Conduct.cpp)
    double temptation(Id person, double pressure) const;
    Id lapse(Id person, ConductKind kind, double severity, Id incident);
    void witness(Id conduct, const std::vector<Id>& present);
    void expose(Id conduct, Id source);
    void openConductCase(Id conduct);
    bool conductFinding(Investigation& v, const Incident& inc);
    void discipline(Conduct& c, int more); ///< `more` is the number of further allegations in the same case
    void applySanction(Id person, Sanction s);
    void ruleCheck(Rule r, bool kept);

    // Events
    void incidentsHour();
    int unitsNeeded(const NeedDef& n, double severity) const;
    void incidentReport(Id incident);
    void incidentUpdate(Id incident);
    void dispatch(Incident& inc);
    void closeIncident(Incident& inc, IncidentStatus status, const std::string& outcome);
    void openInvestigation(const Incident& inc);
    void investigationsDay();
    void assignInvestigator(Investigation& v);
    void accountabilityHour();
    void oversightDay();
    void oversightMonth();
    void recommend(Agency& ag, Policy policy, const std::string& why);
    void settleRecommendation(Recommendation& r, AdviceStatus answer);
    void jointOperationsDay();
    void setProtocol(Id lead, Id other, Id type, const std::string& by);
    void incidentDamage(Incident& inc);
    const IncidentTypeDef& def(const Incident& inc) const { return at(w.scenario.incidentTypes, inc.type); }

    // Recovery and economy
    Id strike(TargetKind kind, Id target, double severity, double impulse, Id incident, DamageCause cause, int cell);
    int likelyCell(TargetKind kind, Id target, DamageCause cause, Rng r) const;
    void shatter(Damage& d, double impulse) const;
    void estimate(Damage& d);
    void undoWork(const Damage& fresh);
    double openShare(TargetKind kind, Id target, Id except = kNone) const;
    void refreshTarget(TargetKind kind, Id target);
    void recoveryStep(Id damage, int visit);
    void recoveryDay();
    void leaveSite(Damage& d);
    void applyDamageEffect(Damage& d, double severity);
    void liftCordon(Damage& d);
    void restore(Damage& d);
    void migrate(const Json& root);
    void confidenceDay();
    void economyDay();
    void economyMonth();
    void vehicleDelivery(Id agency, int kind);

    mutable std::vector<Id> prevEdge_;
    mutable std::vector<double> cost_;
    mutable std::vector<uint32_t> stamp_;
    mutable uint32_t round_ = 0;
};

/// Loads a scenario file's text together with the shared incident catalogue.
std::string loadScenario(const std::string& scenarioText, const std::string& incidentCatalogueText, Scenario& out);

} // namespace metro
