// SPDX-License-Identifier: Apache-2.0
// The simulation: advances World by processing events in (time, sequence) order. Each group of methods is implemented in the
// folder of its subsystem. Nothing here depends on rendering, wall-clock time or Unreal Engine.
#pragma once
#include "Navigation/OnFoot.h"
#include "Physics/Fracture.h"
#include "World/Interior.h"
#include "World/Street.h"
#include "World/World.h"

#include <memory>
#include <set>
#include <unordered_map>

namespace metro {

namespace threat {
struct Observer;
}

class CognitionProvider;
namespace physics {
struct Walker;
}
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

class BattleGround;
std::string factionName(Id network); ///< the made-up name of a group (Events/Engagements.cpp)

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
    int specialistOf(const Unit& u) const; ///< the Specialism of a crew on duty in its own vehicle, or -1
    bool standsBack(const Unit& u) const;
    uint64_t stateHash() const { return fnv1a(save()); }
    /// Processes every event up to and including `t`. Splitting a span into smaller calls never changes the result.
    void advanceTo(SimTime t);
    void advance(SimTime dt) { advanceTo(w.now + dt); }
    /// Applies and records an outside decision at the current time. Returns an empty string, or why it was refused.
    std::string apply(Command c);

    // --- Transportation/ ----------------------------------------------------------------------------------------------------
    /// `through`: also along closed roads, for crews that are let past the barrier.
    std::vector<Id> findPath(Id from, Id to, bool water, bool emergency, bool landDriver = false, bool through = false) const;
    /// Stopped vehicles occupying the directed lane, excluding designated parking spaces.
    int stationaryObstructions(Id edge, Id from) const;
    SimTime obstructionDelay(Id edge, Id from) const;
    // Geometric, read-only sweep along a directed road's interior. Contacts
    // are sorted by first contact distance, then permanent vehicle identity.
    struct ClearanceContact {
        Id vehicle = kNone;
        double distance = 0;
    };
    struct RoadClearance {
        bool valid = false;
        double length = 0;
        std::vector<ClearanceContact> contacts;
    };
    RoadClearance roadClearance(Id edge, Id from, VehicleKind kind = VehicleKind::Sedan, Id ignoreVehicle = kNone) const;
    double pathSeconds(const std::vector<Id>& path, bool emergency) const;
    double edgeSeconds(const Edge& e) const;
    void closeEdge(Id edge);
    void openEdge(Id edge);
    struct StandingCar { ///< with the direction it points in
        Id vehicle;
        double x, y, c, s, half;
        bool covers(double px, double py) const {
            const double dx = px - x, dy = py - y;
            return std::abs(dx * c + dy * s) < half && std::abs(dy * c - dx * s) < 1.05;
        }
    };
    void carsAround(double x, double y, double reach, std::vector<StandingCar>& out) const;
    /// Physical position now, in the lane or on the pavement that the trip follows.
    /// `z`, when asked for, is the height of the ground there; it is 0 everywhere in a generated city.
    void moverPosition(const Mover& m, double& x, double& y, double& heading, double* z = nullptr) const;
    void vehiclePosition(const Vehicle& v, double& x, double& y, double& heading, double* z = nullptr) const;
    int seatOf(Id vehicle, int64_t who) const;
    RoadSpot streetSpot(Id edge, double along, double right, bool fromKerb = false) const;
    void bodyPosition(const Body& b, double& x, double& y, double& heading, double* z = nullptr) const;
    void placePosition(const Place& p, double& x, double& y, double& heading, double* z = nullptr) const;
    Id nodeOf(const Place& p) const;
    Point2 doorOf(const Building& b) const;
    const Parking& parking() const { return *parking_; }
    bool fights(const Fighter& f) const; ///< takes part in a clash at this second
    Firearm& firearm(int64_t who, Id item);
    void memberLost(Id civilian);                ///< a member of a group is gone for good
    const Firearm* firearmOf(int64_t who) const; ///< nullptr until it has mattered
    const Interior& interior(Id building) const; ///< its rooms, worked out once
    /// The entry in which a crew looks for somebody in a house at the moment.
    const Operation* operationInside(Id unit) const;
    Id parkedIn(Id space) const { return at(taken_, space); } ///< vehicle standing in a space or turning into it, or kNone
    bool atBase(const Vehicle& v) const;                      ///< stands on the premises of its home building
    bool roadworthy(const Vehicle& v) const; ///< dented at most: it stays in service until the workshop has time for it

    // --- Command/ -----------------------------------------------------------------------------------------------------------
    const Assignment* assignmentOf(Id unit) const;                              ///< what it is doing, or null
    double fuelOf(Id vehicle) const;                                            ///< 0 to 1
    std::string cannotGo(Id vehicle, bool& later, bool recalled = false) const; ///< why a player cannot send it now

    // --- Aviation/ ----------------------------------------------------------------------------------------------------------
    std::vector<LandingSite> landing; ///< of the map this city was built from; not saved, see findSites
    const Aircraft* aircraftOf(Id vehicle) const;
    bool aloft(Id vehicle) const; ///< a helicopter that is not simply standing there
    bool flyable() const;         ///< weather in which crews take off for a new call
    physics::Wind windNow() const;
    VehicleKind helicopterFor(const Agency& ag) const; ///< or Count

    // --- Institutions/ ------------------------------------------------------------------------------------------------------
    /// Ranks the agencies competent for an incident, best first. Scores within 0.5 of each other mean contested jurisdiction.
    struct Claim {
        Id agency = kNone;
        double score = 0;
        bool primary = false;
    };
    std::vector<Claim> jurisdictionFor(const Incident& inc) const;
    /// The section with this rule that covers the matter and the agency, or null (Institutions/Law.cpp).
    const SectionDef* section(std::string_view rule, const std::string& matter = "", const Agency* ag = nullptr) const;
    double lawful(std::string_view rule, double otherwise) const; ///< its value, or `otherwise` where no Act says anything
    bool emergency() const;
    double freeShare(Id agency, Capability cap) const;
    const Official* chief(const Agency& ag) const;
    Official* chief(const Agency& ag);
    int headcount(const Agency& ag) const;
    int vehiclesReady(const Agency& ag) const;
    /// The appointed post of a member, or null.
    const Position* postOf(const Person& p) const;
    bool rostered(const Person& p, SimTime shiftStart) const; ///< due to work the shift that starts then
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
    /// Hears those who were there, and later decides on what they said (Events/Inquiry.cpp).
    void openInquiry(Inquiry q, const PoliceContact* k);
    void closeInquiry(Inquiry& q);
    Id createIncident(Id type, Id district, double severity, Id parent = kNone, Id edge = kNone, Id building = kNone);

    // --- Recovery/ ----------------------------------------------------------------------------------------------------------
    /// Records damage of a given severity. `cell` is the component where it began; without one the simulation picks a likely
    /// place. Returns the record that now holds it, which may be an earlier one that nobody has surveyed yet, or kNone.
    Id addDamage(TargetKind kind, Id target, double severity, Id incident, DamageCause cause = DamageCause::Impact,
                 int cell = kNone);
    /// The same for a blow measured by a physics engine: the target's material decides what the impulse breaks.
    Id addImpact(TargetKind kind, Id target, double impulse, int cell);
    int cellsOf(TargetKind kind, Id target) const; ///< number of components, or 0 when the target cannot be damaged
    Id houseAt(double x, double y) const;          ///< the building around this point
    bool outside(double x, double y) const { return inSight(x, y, x, y); } ///< in no building
    bool inSight(double ax, double ay, double bx, double by) const;        ///< no building in between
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

    /// Busy with somebody (Events/Justice.cpp); `battles` counts those of Operations Mode as well.
    bool engaged(Id unit, bool battles = true) const;

    // Operations Mode, Events/Engagements.cpp
    const Engagement* engagementNow() const; ///< the fight that is planned or goes on, or null
    const Engagement* engagementAt(Id incident) const;
    const combat::Combatant* combatant(int64_t who) const; ///< somebody's part in it, or null
    TeamKind teamKind(const Unit& u) const;                ///< what a crew on duty can be sent for, or Count
    bool teamFree(const Unit& u) const;

    /// Where an officer belongs in the shape in which the group goes to a standoff; false when they go their own way.
    bool formationSpot(const PoliceContact& k, const std::vector<size_t>& fit, Id officer, Point2& spot) const;

  private:
    friend class est::Establishment; ///< Establishment/: officials, divisions, equipment and accountability
    friend class BattleGround;       ///< Events/BattleGround.h: walls, doors and vehicles for the combat core

    // World
    Rng& rng(Stream s) { return w.rng[static_cast<size_t>(s)]; }
    void schedule(SimTime t, EventType type, Id a = kNone, Id b = kNone);
    void process(const Event& e);
    void log(LogCategory c, int level, std::string text, Id agency = kNone, Id incident = kNone);
    void buildMap();
    void importMap();
    void hourTick();
    void dayTick();
    void monthTick();

    // Transportation
    /// How a place joins the street: `out` runs from the place toward the mouth, which is `along` metres down `edge`.
    struct Access {
        Id edge = kNone;
        double along = 0;
        int side = 0;
        Point2 out[3];
        int count = 1;
    };
    struct Track {
        std::vector<Point2> p;
        double length() const;
    };
    Access accessOf(const Place& p) const;
    Track trackOf(const Mover& m) const;
    double distanceAlong(const Mover& m, double trackLength) const;
    const Crash* crashing(Id vehicle) const; ///< the collision that this vehicle is in at this moment
    void recordTravel(const Mover& m);
    Id startMover(MoverKind kind, Id owner, const Place& from, const Place& to, TravelMode mode, double speedFactor,
                  bool emergency, SimTime delay = 0, Id vehicle = kNone);
    void lanePosition(const Mover& m, const Track& t, double& x, double& y, double& heading, double* z) const;
    void carry(Mover& m, Id edge);
    // Emergency/RightOfWay.cpp
    double surface() const;                  ///< share of the dry grip that the weather leaves
    double cornerPace(const Mover& m) const; ///< speed at which the driver takes the next junction
    void planStroll(Mover& m);               ///< motion and end of a stretch off the network
    void driveEdge(Id mover, double seconds);
    /// What makes a driver on a road change plans.
    struct Order {
        Id mover = kNone;
        SimTime notBefore = 0; ///< the junction ahead is taken until then
        double halt = -1;      ///< metres along the stretch where they stop, if at all
        double resume = 0;     ///< when they go on from there
        std::vector<Swerve> swerves;
    };
    std::vector<Id> onStretch(Id edge, Id from) const; ///< drivers on one side of a road, the first to leave it first
    void restream(Id edge, Id from, const std::vector<Order>& orders);
    void makeWay(Id unit);                              ///< everybody ahead lets a crew with blue lights pass
    void clearJunction(Id node, Id edge, SimTime when); ///< nobody else crosses while such a crew does
    void brakeFor(Id vehicle, Id edge, Id from);        ///< drivers behind a vehicle that has stopped in the road
    bool overtake(Id mover, SimTime ready);
    // Emergency/Crash.cpp
    void collide(Incident& inc, Id mover);
    void crashSettled(Id incident);
    void emergencyFound();
    // Emergency/SceneControl.cpp
    ControlledScene* controlled(Id incident); ///< while it is not over
    const ControlledScene* controlled(Id incident) const;
    bool does(const Unit& u, Capability cap) const;
    void noteScene(ControlledScene& s, std::string text);
    void chargeScene(ControlledScene& s, double cost);
    void sceneBegins(Id incident, Id unit);
    void sceneArrived(Id unit);
    std::vector<Id> crewsAt(const ControlledScene& s) const;
    std::vector<Capability> sceneWants(Id incident) const;
    bool sceneNeeds(Id incident, const Unit& u) const;
    bool sceneHolds(Incident& inc);
    std::vector<Id> sceneKeeps(Id incident, const std::vector<Id>& units);
    bool sendToScene(ControlledScene& s, Capability cap);
    void sceneStep(Id incident);
    void sceneEnds(Id incident, bool orderly);
    bool hostileAt(Id incident) const;
    bool sceneChore(Beat& b);
    void sceneDone(Beat& b);
    void findingToFile(Id incident, const Finding& f);
    void sceneToFile(Investigation& v);
    void roundScene(Mover& m, Id edge);
    // Emergency/Rescue.cpp
    void trap(Id patient, Id incident, TrapKind kind, Id vehicle, Id building, double seconds);
    bool held(Id patient) const;
    void setFree(Trapped& k, Id person);
    void fireStep(Id incident);
    void rescueStep(Id incident);
    void rescueDone(Beat& b, size_t task);
    void carried(const Beat& b);
    void stepAside(const Vehicle& v); ///< officers at work leave the spot where a vehicle comes to stand
    void emergencyArises(Id incident);
    // Emergency/Search.cpp
    SearchEffort* searchFor(Id incident);
    const SearchEffort* searchFor(Id incident) const;
    bool goesMissing(Id incident);
    bool missingAt(const SearchEffort& s, double& x, double& y) const;
    void searchBegins(Id incident);
    void searchSectors(SearchEffort& s);
    void searchClue(SearchEffort& s);
    bool searchHolds(Incident& inc) const;
    void searchStep(Id incident);
    void searchEnds(Id incident, SearchStage how);
    // Emergency/Boarding.cpp
    void throughDoor(int64_t who, Id vehicle, int seat, bool out, SimTime delay = 0);
    SimTime outOfDoor(int64_t who) const;
    void mayBreakDown(Id mover, double metres);
    void breakdown(Id mover, int generation);
    void proceed(Id mover);
    void enterEdge(Id mover);
    void approach(Id mover);
    void moverStep(Id mover, int generation);
    void stopMover(Id mover);
    void moverArrived(Id mover);
    void createServices();
    void serviceNext(MoverKind kind, Id index);
    void trafficDay();
    void haltVehicle(Id vehicle);
    void scrap(Id vehicle);
    // Command/Tasking.cpp
    bool directing_ = false; ///< while an order of a player is carried out
    std::string openTasking();
    void refill(Id vehicle);
    Assignment* openTask(Id unit);
    void taskBegins(const Unit& u, Id node, UnitStatus status);
    void taskEnds(Id unit, TaskResult result, TaskReason reason);
    void finishTask(const Unit& u, TaskReason otherwise);
    void taskArrived(const Unit& u);
    void taskAbandoned(const Unit& u);
    void commandStep(Id share);
    void checkTask(Id unit);
    void checkFlight(Id unit, Assignment& a);
    Id stagingPlace(Id incident, bool boat) const;
    bool heldBack(const Unit& u, Id incident = kNone) const; ///< waits with its group for another incident
    void leaveTask(Id unit);
    bool directUnit(const UnitGroup& g, Id vehicle);
    Id substituteFor(Id vehicle, const UnitGroup& g, double x, double y) const;
    std::string groupCommand(const Command& c);
    void remindGroup(UnitGroup& g);
    // Aviation/Flight.cpp
    Aircraft* aircraftOf(Id vehicle);
    double clearOver(double ax, double ay, double bx, double by, double half) const;
    void findSites();
    bool siteFree(Id site, Id vehicle) const;
    Id siteNear(double x, double y, double reach, Id vehicle) const;
    Id nodeNear(double x, double y) const;
    void baseAircraft(Vehicle& v);
    std::string establishAir(Id agency, bool ready);
    void turnround(Aircraft& a);
    bool aircraftDue(const Vehicle& v) const;
    double fuelHome(const Aircraft& a, double x, double y) const;
    bool airReady(const Unit& u, const Aircraft& a) const;
    void askAir(Incident& inc);
    void watchFrom(Aircraft& a, FlightTask task, double x, double y, Id incident, SimTime length);
    bool patrolFlight(const Unit& u);
    void fly(Id unit, Id node, UnitStatus status, SimTime delay);
    void nextFlightStep(Aircraft& a, SimTime t);
    void otherCourse(Aircraft& a);
    void flightStep(Id vehicle, Id what);
    void watching(Id vehicle);
    void aircraftStranded(Id vehicle);
    Id airliftFor(const Patient& p);
    const Aircraft* carrierOf(Id patient) const;
    bool onCall(est::DivisionKind k) const;
    void layoutParking();
    void importedParking(std::shared_ptr<Parking> made);
    void indexVehicles();
    void addStanding(const Vehicle& v);
    void removeStanding(const Vehicle& v);
    std::vector<std::pair<Id, int>> stationaryLanes(const Vehicle& v) const;
    void putVehicle(Vehicle& v, const Place& place);
    void assignBay(Vehicle& v);
    Id findSpace(const Vehicle& v, Id building, Id node, bool works) const;
    Place kerbAt(Id node, Id edge, double length) const;
    Id addServiceVehicle(VehicleKind kind, Id home, const std::string& callsign);
    void strand(Id vehicle);
    void sendTows();
    void towArrived(Id truck);
    void towNext(Id truck);

    // Population
    void createCivilians();
    void civilianNext(Id civilian, int chain);
    void planCivilian(Id civilian, SimTime delay);
    void civilianArrived(Id civilian);
    void civilianTravel(Civilian& c, Id building, CivilianState then);
    void civilianEnter(Civilian& c, Id building);
    void civilianLeave(Civilian& c);
    void civilianRecovered(Id civilian);
    Id nearestHospital(Id node) const;
    void injureCivilians(Incident& inc, int count);
    void reactToIncident(Incident& inc);

    // Journeys of residents and officers
    Body& bodyOf(MoverKind kind, Id id);
    void settle(); ///< gives everybody a home, vehicles a space, and all of them a place
    void settleOfficer(Person& p, Rng& r);
    void giveCar(Body& b, Id home, Id civilian, Id officer, Rng& r);
    void journey(MoverKind kind, Id id, const Place& goal, TravelMode mode, SimTime delay = 0);
    void nextLeg(MoverKind kind, Id id, SimTime delay = 0);
    void legDone(const Mover& m);
    bool worksAt(MoverKind kind, Id id, Id building) const;
    TravelMode chooseMode(const Body& b, const Place& from, const Place& goal, Rng& r) const;
    void abandonJourney(Body& b); ///< stops where the person is now, and the car with them
    void officerMoves(Id person);
    bool crewTogether(const Unit& u) const; ///< everybody is where the vehicle is
    void board(const Unit& u);
    void alight(const Unit& u);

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
    Id reservedFor(const Vehicle& v) const;
    void shiftChange();
    void standDown(Id unit); ///< at once when the vehicle is at its station, otherwise as soon as it is back
    void disband(Unit& u);
    void fieldUnit(Vehicle& v, const std::vector<Id>& crew, double briefing);
    void relieve(Id vehicle);
    void patrolNext(Id unit, int chain);
    void planPatrol(Id unit, int minMinutes, int maxMinutes);
    void unitArrived(Id unit);
    void personRecovered(Id person);
    void releaseUnit(Id unit);
    void sendUnit(Id unit, Id node, UnitStatus status); ///< Returning goes to the vehicle's own space whatever `node` says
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
    // Autonomous regional systems, independent from the minister's commands.
    void regionalFound();
    void regionalDay();
    void regionalHour();
    void regionalIncident(Incident& inc);
    bool regionalCrowd(Incident& inc, bool ending = false);
    void regionalReport(const Incident& inc, Id agency, bool observed);
    void regionalCare(Incident& inc, bool ending = false);
    void incidentsHour();
    int unitsNeeded(const NeedDef& n, double severity) const;
    int unitsJudged(const Incident& inc, const NeedDef& n, double severity) const;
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

    // Residents as characters (Events/Society.cpp). The rest of the simulation asks `w.society.enabled` first.
    struct Call { ///< what is already known about the incident that is being created
        bool active = false;
        Id offence = kNone, agency = kNone, patient = kNone;
        Place place;
        SimTime clock = kNone; ///< time of the day at which the crews set out
    };
    Character& soul(Id civilian) { return at(w.society.people, civilian); }
    void societyFound();
    void societyHour();
    void societyDay();
    void recallPerson(Id civilian, RecallKind kind, Id other, double weight);
    Place doorstep(Id building, double aside = 0) const;
    Place kerbBeside(const Place& p, double size, double clear = 0) const;
    const Place* spotOf(Id incident) const;
    bool atLarge(const Civilian& c) const;
    bool idle(const Civilian& c) const;
    void returnCar(Id civilian);
    void stepOut(Civilian& c, const Place& where);
    void setOut(Id civilian, const Place& goal, Errand errand, Id task);
    void goHome(Id civilian);
    void errandArrived(Id civilian);
    void meetingArrived(Id meeting);
    void meetingEnd(Id meeting);
    bool personal(const IncidentTypeDef& t) const;
    bool confrontation(const IncidentTypeDef& t) const;
    void temptationHour(const IncidentTypeDef& t, Id district, double severity);
    Id offend(OffenceKind kind, Id district, double severity, Id network,
              Id victim = kNone); ///< a `victim` is somebody whom a group goes for
    void offenceAct(Id offence);
    void sightings(Offence& o);
    void offenceStep(Id offence);
    void offenceKnown(Id offence, Id finder = kNone);
    void networksDay();
    // Legislation (Institutions/Law.cpp)
    void lawFound();
    void lawHour();
    void lawDay();
    void breach(std::string_view rule, Id agency, Id person, Id incident, std::string text);
    void breachFound(Breach& b);
    Plea* agreementFor(const Incident& inc, Id helper);
    bool mayAssist(const Incident& inc, const Agency& helper, Capability cap, bool claimant);
    bool askAssistance(Id agency, const Incident* inc, Capability cap);
    void emergencyDecided(const Request& r, bool approve, const std::string& by);
    void caseHolder(Investigation& v, Case& f, const Offence& o);
    bool sharedWith(const Assessment& a, const Case& f) const;
    void shareAssessments();
    void ownEnquiries();
    void assessmentsDay();

    // Police and residents (Events/Justice.cpp)

    bool inContact(Id civilian) const;
    bool facesSomebody(Id person) const;
    void crewFree(Id unit);
    Id startContact(Id unit, Id civilian, Purpose purpose, Id incident, Id offence, Id file = kNone);
    void endContact(PoliceContact& k, const std::string& outcome);
    void contactStep(Id contact);
    // Possible danger (Events/Standoff.cpp)
    void openDoors();
    const nav::OnFoot& ways() const;
    Point2 freeGround(double x, double y) const;                      ///< the place itself, or the nearest one outside the walls
    double walkTo(Place& me, const Place& goal, double metres) const; ///< on foot, around buildings; returns what is left
    threat::Observer observerOf(Id person) const;
    double expectation(Id person, Id district) const;
    void threatened(PoliceContact& k);
    void gather(PoliceContact& k);
    bool perceive(PoliceContact& k); ///< one second; true when an officer sees a danger that changes everything
    void standoffStep(PoliceContact& k);
    void subjectMoves(PoliceContact& k);
    void defend(PoliceContact& k, size_t view);
    void moment(const PoliceContact& k, MomentKind kind, Id officer, bool byPerson, bool effect = false, std::string tool = {});
    void keepMoment(Moment m);
    // Factions.cpp
    Id groupLeader(const CrimeNetwork& n) const;
    void feudNote(Feud& f, const std::string& text);
    void residentsMove();
    void feudsDay();
    void clashPlanned(Id feud);
    Clash* clashAt(Id incident);
    void clashMoment(const Clash& c, MomentKind kind, Id who, Id target, bool effect, const std::string& tool = {});
    void clashHeard(Clash& c, bool loud);
    void clashHurts(Id clash, int victim, Id by, double harm);
    bool fallsBack(Clash& c, int side, SimTime endurance); ///< whether this side has pulled back to gather again
    ClashAim clashAim(const Clash& c, int side) const;
    Point2 rallyPoint(const Clash& c, const Fighter& f) const;
    int opponent(const Clash& c, const Fighter& me, double& away) const;
    void clashPoliced(Id clash);
    bool coverNear(const PoliceContact& k, const Impression& v, Point2& spot) const;
    void clashStep(Id id);
    void clashOver(Id id, const std::string& outcome);
    bool clashHolds(Incident& inc);
    // Firearms.cpp
    const Body& bodyOf(int64_t who) const;
    void handles(Id contact, MomentKind kind, int64_t who, int64_t target, const std::string& tool = {});
    bool readyToFire(Firearm& f, Id contact, int64_t target);
    void holster(int64_t who, Id contact, int64_t target);
    Discharge& discharge(Firearm& f, Id contact, Id incident, int64_t target, bool hit, const std::string& tool);
    void goesWide(Discharge& d);
    /// How far from (x, y) in the direction `way` the wall is behind somebody at `metres` in a room.
    double wallBehind(Id building, int floor, double x, double y, double way, double metres) const;
    void startle(Point2 from);
    void reviewDischarges(const PoliceContact& k);
    void seize(PoliceContact& k);
    void firearmsDay();
    void loseOfficer(Patient& p);
    void officerDown(Id officer, double harm, Id incident);
    void takenFromCrew(Id officer);
    bool fitToGo(Id unit);               ///< leaves those who wait for an ambulance; false if nobody remains
    Place outdoors(const Body& b) const; ///< the same spot as a point in the open
    bool inCare(Id officer) const;
    void teamStep(PoliceContact& k, const std::vector<size_t>& fit, size_t speaker, bool hurt);
    bool teamWanted(Id incident) const;
    void aidStep(PoliceContact& k);
    void takeCover(PoliceContact& k);
    Response taskOf(const PoliceContact& k, const std::vector<size_t>& fit, size_t n, size_t speaker) const;
    // Formation.cpp
    void leadStep(PoliceContact& k, const std::vector<size_t>& fit, int hurt);
    double leadPace(const PoliceContact& k, const std::vector<size_t>& fit) const;
    void noteDecision(const PoliceContact& k, const Impression& v, Response next, double distance, int colleagues);
    void concludeDecisions(const PoliceContact& k, const std::string& outcome);
    // What can be seen of ordinary police work (Events/Scene.cpp)
    void callerWaits(const Incident& inc);
    bool callerHeard(Id unit);
    void takeUpWork(Id unit);
    void beatStep(Id person);
    void nextChore(Beat& b);
    void giveRoom(Beat& b) const;
    SimTime walkBack(Id unit); ///< the crew returns to its vehicle; how long that takes
    Point2 aroundCars(const Place& from, const Place& to) const;
    Point2 beside(const Place& them, double angle, double reach) const; ///< the nearest clear spot next to somebody
    /// Like stepToward, but around people and cars that are in the way. Returns the distance that is left.
    double stride(Place& me, double x, double y, double metres) const;
    Place freeSpot(Place wanted, const Place& me, double gap = 0.55) const; ///< there, or as near to it as nobody stands yet
    bool roomAt(double x, double y, const Place& me, double nearest = 0.6) const; ///< no car there and nobody else
    Id carAt(double x, double y) const;
    bool clearOfCars(double x, double y) const { return carAt(x, y) == kNone; } ///< nobody can stand where a car is parked
    // Fires in buildings (Events/Evacuation.cpp)
    void fireAlarm(Id incident);
    void alarmStep(Id evacuation);
    Place musterPoint(Id building);
    // Contested acts (Events/Inquiry.cpp)
    Nature natureOfError(Id person) const;
    void afterForce(PoliceContact& k, Nature truth, double harm);
    void detentionReview(const Custody& h, double evidence, bool charged);
    void inquiriesDay();
    void leadershipAnswers(Agency& ag);
    void carryAway(Id unit, Id building);
    void workDone(Incident& inc, const Unit& gone);
    void delivered(Id unit);
    void dropTask(Id unit);
    void crewLooks(Id unit);
    Id caseOf(Id incident) const;
    void openFile(const Investigation& v);
    double weightOf(const Case& f, Id person) const;
    Id lookalike(Id person);
    void hearWitness(Case& f, Id civilian);
    bool caseDay(Investigation& v, Id file, double gain);
    void seekArrest(Case& f);
    void operationOver(Id incident);
    // Rooms (Events/Indoors.cpp)
    const Operation* operationSearching(Id unit) const;
    void indoorStep();
    bool indoorWish(const Person& p, RoomKind& room, int& choice, int& act) const;
    // Planned arrests (Events/PlannedArrest.cpp)
    void applyForArrest(Case& f);
    void operationStep(Id operation);
    void operationNext(Operation& op, SimTime t);
    /// With a time, the crews are called together at once to leave then, and the danger is taken for at least `risk`.
    void operationPlanned(Operation& op, SimTime leaves = 0, double risk = 0);
    // Operations Mode, see Campaign.cpp
    double nerveOf(Id civilian) const;
    std::string beginCampaign();
    Id missionStreet(double room, bool country = false, int ground = -1);
    bool lined(double x, double y, int ground) const;
    bool missionArmed(Mission& m);
    bool missionGroups(Mission& m);
    bool missionArrest(Mission& m);
    void missionFound();
    void missionStep(Id id);
    // Engagements.cpp
    Engagement* engagementNow();
    bool missionBattle(Mission& m);
    std::vector<Id> factionPeople(Id network, int count);
    void factionStands(Engagement& e, int side, const std::vector<Id>& who, Id network, Point2 middle, combat::Spot threat);
    Id nearestTeam(TeamKind kind, double x, double y) const;
    bool sendTeam(Engagement& e, Id unit, bool reserve);
    void engagementPlanned(Engagement& e);
    void engagementJoined(Engagement& e);
    void engagementEvents(Engagement& e, const std::vector<combat::Event>& events);
    void engagementDecided(Engagement& e);
    void engagementSecured(Engagement& e);
    void battleStep(Id engagement);
    void openGround(Engagement& e);
    void beatsEnd(const Unit& u);
    std::string campaignCommand(const Command& c);
    void operationBriefing(Operation& op);
    void operationDeparts(Operation& op);
    void operationEncounter(Operation& op);
    void operationPositions(Operation& op, const std::vector<Id>& crews);
    void operationEnds(Operation& op, OpResult result, const std::string& note);
    void postpone(Operation& op, const std::string& why);
    void noteOn(Operation& op, std::string text) { op.notes.push_back({w.now, std::move(text)}); }
    Operation* operationAt(Id incident);
    bool operationHolds(Incident& inc);
    bool atDoor(Id unit) const;
    void takeIn(const PoliceContact& k, Id building);
    void custodyStep(Id custody);
    void solved(const Case& f);
    void vehicleFound(Id vehicle);

    // Casualties (Events/Care.cpp)
    Id newPatient(Id civilian, double harm, Id incident);
    /// Somebody in the open was hurt by a player on foot. Returns why it cannot be so, or nothing.
    std::string hurtInStreet(int64_t who, double harm);
    // Entry.cpp: crews inside a building.
    Stay* stayOf(int64_t who);
    void walkInside(int64_t who, Id building, int room, int spot, SimTime from);
    Place placeInside(Id building, const IndoorSpot& at_) const;
    void goIn(Operation& op, Id unit);
    bool startsSearch(Operation& op); ///< false when nobody goes in after all
    bool nextRoom(Operation& op);
    void crewOut(Id unit, Id building);
    void entryStep(Operation& op, const std::vector<Id>& there);
    bool leadOut(PoliceContact& k);
    void leaveHouse(PoliceContact& k);
    void foundInside(PoliceContact& k);
    double strideInside(Id building, int floor, Place& me, double x, double y, double metres) const;
    bool goOut(Indoors& in, std::initializer_list<Place*> line) const;
    void walkIn(Id person, Id building);
    bool walkingOut(Id person) const;
    bool comesOut(Id officer); ///< still inside the house that was searched, on the way to the door
    void walkOut(Id person, Id building, int floor, SimTime wait);
    bool seesPerson(const PoliceContact& k, double x, double y) const; ///< through the open door of the room, if it is indoors
    bool indoorMoves(PoliceContact& k, Impression& v, size_t n, Id hurt);
    void comeInside(PoliceContact& k);
    void throughBack(PoliceContact& k);
    void enter(Id person, Id building);
    void followsIn(const Operation& op, Id person);
    bool reachInside(Patient& p, Id person, double side);
    void slipOut(const Operation& op, PoliceContact& k, const std::vector<Id>& there);

    // Threats.cpp: groups that last, what they plan, and what it does to the city.
    void groupsFound();
    void arises(Id type, Id district);
    OffenceKind plotOf(Id network);
    void groupsDay();
    void offenceBears(const Offence& o); ///< what a finished offence changes for the group, the service or the public
    void homicide(Id victim);
    void failureLookedAt(const Incident& inc);
    bool disrupted(Id agency) const;
    bool assessmentsClash(Id& a, Id& b, Id& district);
    Id betterFounded(const Incident& inc, Id guess);
    void clashSettled(const Incident& inc, Id right);
    void careFor(Id unit);
    // Specialists.cpp
    bool underThreat(const Place& there) const;
    const Place& whereLies(const Patient& p) const;
    bool supportNear(const Unit& medics, const Patient& p) const;
    bool mayGoIn(const Unit& medics, const Patient& p) const;
    bool supportAsked(Specialism kind, Id incident) const;
    void askSupport(Specialism kind, Id incident, Id contact, Id by);
    void wantSpecialists(PoliceContact& k, const std::vector<size_t>& fit, size_t speaker);
    void callRescuers(const Patient& p);
    Id freeTeam(const Incident& inc, Specialism kind);
    bool supportWanted(const Support& s) const;
    bool supportNeeds(Id incident, Id unit) const;
    void supportEnds(Support& s, const std::string& outcome);
    void supportStep(Id id);
    void flyOrRoll(Support& s);
    bool watches(const Support& s, const PoliceContact& k) const;
    bool seesThroughDevice(const PoliceContact& k, Id officer) const;
    void pickCasualty(Support& s);
    Point2 outOfDanger(const Place& from) const;
    bool supportChore(Beat& b);
    void supportsOver(Id incident);
    void commit(Incident& inc, Id unit); ///< sends a crew to an incident
    int waitingPatients(Id incident) const;
    void patientsWait(Id incident);
    void careStep(Id patient);
    void admit(Patient& p);
    void lose(Patient& p);
    void patientsLeft(Id incident);
    Id fallsIll(Id district);

    // Assemblies (Events/Assembly.cpp)
    void planAssembly(Id district, Cause cause);
    Cause grievance(Id district);
    Id assemblyOf(Id incident) const;
    void assemblyCalled(Id district, Cause cause);
    Place standing(const Assembly& a, int i) const;
    RoadSpot routeSpot(const Assembly& a, double metres, double aside, Id* node = nullptr, Id* edge = nullptr) const;
    void assemblyArrived(Id assembly, Id civilian);
    void assemblyLost(Id assembly, Id civilian);
    void leaveAssembly(Assembly& a, Attendee& m);
    void crowdStep(Id assembly);
    void walkCrowd(Assembly& a, std::vector<physics::Walker>& crowd, const std::vector<int>& who);
    void march(Assembly& a);
    void moods(Id assembly);
    void unlawfulAct(Id assembly, Id civilian, OffenceKind kind);
    bool assemblyHolds(Incident& inc);

    // Recovery and economy
    Id strike(TargetKind kind, Id target, double severity, double impulse, Id incident, DamageCause cause, int cell);
    int likelyCell(TargetKind kind, Id target, DamageCause cause, Rng r) const;
    void shatter(Damage& d, double impulse) const;
    void estimate(Damage& d);
    void undoWork(const Damage& fresh);
    double openShare(TargetKind kind, Id target, Id except = kNone) const;
    void workshop(const std::vector<std::pair<double, Id>>& queue);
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

    // Worked out from the world, never saved.
    std::shared_ptr<const Parking> parking_ = std::make_shared<Parking>();
    std::vector<Id> taken_, reserved_;                ///< by space: the vehicle in it, and the vehicle it belongs to
    std::vector<Id> standing_;                        ///< vehicles that stand in the street
    std::vector<std::array<int, 2>> stationaryLanes_; ///< derived directional occupancy, indexed by edge
    Call call_;                                       ///< only while createIncident runs
    mutable std::unordered_map<Id, Interior> plans_;
    mutable nav::OnFoot ways_; ///< for lines of sight and ways on foot, see ways()
    mutable bool walled_ = false;
    Id goal_ = kNone;    ///< building that a crew is sent to, only while sendUnit runs
    Id sector_ = kNone;  ///< the same for a street to search
    double along_ = 0.5; ///< and where in it, as a share of its length
    bool quiet_ = false; ///< the same: without blue lights
    mutable std::vector<Id> prevEdge_;
    mutable std::vector<double> cost_, ahead_;
    mutable std::vector<uint32_t> stamp_;
    mutable uint32_t round_ = 0;
};

/// Loads a scenario file's text together with the shared incident catalogue.
std::string loadScenario(const std::string& scenarioText, const std::string& incidentCatalogueText, Scenario& out);

} // namespace metro
