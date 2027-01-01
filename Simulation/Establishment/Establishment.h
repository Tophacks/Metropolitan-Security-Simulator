// SPDX-License-Identifier: Apache-2.0
// The security establishment: everything between the Director's strategic decisions and the officer in the street.
//
// Establishment is a short-lived view over a Simulation; all its data is in World::establishment. The core calls it from a few
// hooks (creation, day, month, appointments, crews, contacts, closed incidents). Nobody outside chooses divisions, commanders,
// officers or equipment: those choices are made here, by the officials concerned.
#pragma once
#include "Establishment/Catalogue.h"
#include "World/Simulation.h"

namespace metro::est {

/// Commands of the establishment use values from 64, clear of CommandType's own.
enum class Directive : int {
    OpenSearch = 64,      ///< a agency
    Interview,            ///< a search, b official, c attribute
    CheckReferences,      ///< a search, b official
    CommissionAssessment, ///< a search, b official
    AnswerConcern,        ///< a concern, b 1 accept or 0 insist
    EvaluateChief,        ///< a agency, x rating 0..1
    CommissionReview,     ///< a agency: an extraordinary independent review
    ReportImpact,         ///< a person, b kind (0 fall, 1 collision, 2 debris), x 0..1: from a physics client
    AttendBoard,          ///< a search: occupy the minister for two simulated hours
    End
};
constexpr const char* kDirectiveNames[] = {"open_search",           "interview_candidate",    "check_references",
                                           "commission_assessment", "answer_concern",         "evaluate_chief",
                                           "commission_review",     "report_physical_impact", "attend_board"};

/// Command names of the core and the establishment together. Returns CommandType::Count for an unknown name.
CommandType commandByName(std::string_view name);
const char* commandName(CommandType type);

/// Regional police appointments are ministry business. Federal, fire/EMS,
/// border and other independent authorities retain their own leadership.
inline bool ministerManaged(const Agency& agency) {
    const bool regional = agency.tier == AgencyTier::Municipal || agency.tier == AgencyTier::Provincial;
    return regional || agency.key == "marine_police" || agency.key == "transit_police";
}

/// The command journal is already saved and replayed. Derive the calendar
/// from it rather than introducing a duplicate persistent clock.
constexpr SimTime kBoardDuration = 2 * kHour;
inline const Command* activeBoard(const World& w) {
    for (auto it = w.commands.rbegin(); it != w.commands.rend(); ++it) {
        if (w.now - it->t >= kBoardDuration) break;
        if (it->type == static_cast<CommandType>(Directive::AttendBoard)) return &*it;
    }
    return nullptr;
}

/// How well the equipment of a unit's present crew matches what their duties require, 0..1; 1 for a world without establishment.
double crewReadiness(const Simulation& sim, Id unit);

class Establishment {
  public:
    explicit Establishment(Simulation& sim) : s(sim), w(sim.w), e(sim.w.establishment) {}

    // Life cycle
    void seed();    ///< random streams; before the first official exists
    void found();   ///< divisions, equipment and records for every agency
    void upgrade(); ///< founds the establishment in a save that predates it
    void day();
    void month(Agency& ag);
    bool owns(CommandType type) const { return static_cast<int>(type) >= 64; }
    std::string apply(const Command& c);

    // Hooks
    void makeProfile(Id official);
    std::string prepareAppointment(Agency& ag, int position, Id official); ///< hires an outsider; explains a refusal
    void appointed(Agency& ag, int position, Id official, bool acting);
    void left(Agency& ag, int position, Id official, const std::string& why);
    /// How much of an agency a lower post concerns: a commander moves one district or division, a deputy the whole agency.
    static double weight(const Position& p) { return p.role == PostRole::Deputy ? 1.0 : 0.35; }
    Id chooseHolder(const Agency& ag, int position);       ///< the chief's choice for a lower post among the officials, or kNo
    bool seated(Id person, Id vehicle) const;              ///< whether the vehicle belongs to the person's division
    void branchChanged(Id person);                         ///< a transfer ends membership of a division that does other work
    double crewFactor(const Incident& inc, const Unit& u); ///< equipment and specialist support, around 1
    /// Somebody complains about how an officer used force. Whether it was right is for the inquiry to find out.
    void sustained(Id agency, double weight) { institution(at(w.agencies, agency)).sustained += weight; }
    /// Extraordinary review, unless there was one within `pause`.
    bool reviewLeadership(Agency& ag, SimTime pause) {
        const auto& past = institution(ag).reviews;
        if (e.schema == 0 || (!past.empty() && w.now - past.back().t < pause)) return false;
        annualReview(ag, true);
        return true;
    }
    void injured(Id person, double harm, const Incident& inc, bool aid = true) { hurt(person, harm, aid, &inc); }
    double protectionOf(Id person);
    bool recorded(Id person); ///< a working body camera
    /// Equipment that this member could defend somebody with; the mildest that fits.
    Id meansOf(Id person, bool firm, bool grave = true);
    std::string toolOf(Id item) const;
    bool firearm(Id item) const; ///< name of the category
    /// Enters the use of it, with wear. Returns its effect, 0..1.
    double used(Id person, Id item, const Incident& inc, double x, double y, const std::string& text);
    void contact(Incident& inc, double peril);    ///< peril is 1 for an average scene and less for a calm one
    void maintainStock(Agency& ag, double money); ///< pays into the equipment accounts and restates the store
    int extraApplicants(const Agency& ag) const {
        return e.schema && at(e.agencies, ag.id).recruitPush > 0 ? 3 + ag.authorisedStrength / 40 : 0;
    }
    void incidentClosed(const Incident& inc, bool good);

    // Shared by the parts and the tests
    double& attribute(Attribute a, Id official);
    double competence(Id official); ///< mean ability; for tests and experiments, never shown to a player
    Profile& profile(Id official) { return at(e.profiles, official); }
    Member& member(Id person);
    Institution& institution(const Agency& ag) { return at(e.agencies, ag.id); }
    static Branch branchOf(DivisionKind k);
    /// Cities whose services act under written law have the specialist divisions and the equipment that goes with them. Older
    /// cities keep the catalogue they were founded with.
    bool modern() const { return w.scenario.society && !w.scenario.legislation.empty(); }
    int kinds() const { return modern() ? kDivisionKinds : kFirstDivisionKinds; }
    void extendCatalogue(); ///< adds the models that a city of an earlier version does not know yet
    const DivisionFacts& factsOf(const Division& d) const { return facts(d.kind); }
    double trust(Id a, Id b) const;
    void shiftTrust(Id a, Id b, double change);
    std::vector<Id> divisionsOf(Id agency) const; ///< not dissolved
    Id openSearch(Agency& ag);

  private:
    Simulation& s;
    World& w;
    State& e;

    bool owns(const Agency& ag, int vehicle) const;
    int today() const { return static_cast<int>(w.now / kDay); }
    double income(const Agency& ag) const { return w.securityEnvelope * ag.budgetShare / 12 * w.economyIndex; }
    std::string stamp() const { return "Day " + std::to_string(today()) + ": "; }
    void note(Division& d, const std::string& text);
    Official& official(Id id) { return at(w.officials, id); }

    // Leadership.cpp
    Id createOutsider();
    void addRecord(Candidacy& c, const Agency& ag);
    std::string interview(Search& q, Candidacy& c, Attribute topic);
    void references(Candidacy& c);
    void assess(Candidacy& c);
    void searchesDay();
    void letGo(Id official, const std::string& why);
    Measure weakest(const Scores& scores) const;

    // Divisions.cpp
    Id createDivision(Agency& ag, DivisionKind kind, bool established);
    void dissolveDivision(Division& d, const std::string& why);
    void join(Id division, Id person);
    void leave(Id person);
    void spreadShifts(const Division& d, Id person);
    int roundTheClock(DivisionKind kind) const;
    bool eligible(const Agency& ag, DivisionKind kind) const;
    int generalists(const Agency& ag) const;
    int resourcesPost(const Agency& ag) const; ///< the deputy in charge of administration, or -1
    Id commanderFor(Agency& ag, const Division& d);
    void appointCommander(Division& d, Id official);
    void draft(Division& d, int count); ///< moves suitable generalists into a division
    void rosterDay();
    void divisionsDay();
    void commanderWeek(Division& d);
    void refresh(Division& d);
    friend class metro::Simulation; ///< founds the air support division, see Aviation/Flight.cpp
    void foundAirSupport(Agency& ag, bool established);
    void shareVehicles(Agency& ag);

    // Logistics.cpp
    Id createItem(int model, const Agency& ag, double condition);
    void stow(Id item);
    void hand(Id item, Id person);
    void distribute(Agency& ag);
    void wear(Agency& ag);
    void inspect(Division& d);
    void procure(Agency& ag);
    int chooseModel(const Agency& ag, Category c, Id buyer, bool specialist);
    int chooseSupplier(Id buyer);
    void ordersDay();
    double kitOf(Id person);
    int storage(const Agency& ag) const;
    friend struct Outlook;

    // Executive.cpp
    void allot(Agency& ag);
    void score(Agency& ag);
    double index(Id official, const Scores& scores) const;
    void plan(Agency& ag);
    void carryOut(Agency& ag, Plan plan, int detail, const std::string& why, double expected);
    void lookBack(Agency& ag);
    void dissent(Agency& ag);
    void raise(Agency& ag, ConcernKind kind, int policy, double suggested, const std::string& text);
    std::string answer(Concern& c, bool accept, const std::string& by);
    void concernsDay();
    void mentoring(Agency& ag);

    // Oversight.cpp
    void openCase(const std::string& kind, Id agency, Id person, double severity, double merit, const std::string& text,
                  Id item = kNo);
    void casesDay();
    void annualReview(Agency& ag, bool extraordinary);
    void hurt(Id person, double harm, bool aid, const Incident* inc = nullptr);
    std::string impact(Id person, int kind, double x);
};

std::string band(double v); ///< broad verbal grade for a value that must not be shown exactly

} // namespace metro::est
