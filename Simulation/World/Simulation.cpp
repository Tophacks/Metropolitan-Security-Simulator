// SPDX-License-Identifier: Apache-2.0
#include "Establishment/Establishment.h"
#include "World/Street.h"

#include <algorithm>

namespace metro {

namespace {
bool later(const Event& a, const Event& b) { return a.t != b.t ? a.t > b.t : a.seq > b.seq; }
constexpr size_t kLogKept = 600;
} // namespace

std::string Simulation::create(const Scenario& scenario, uint64_t seed, bool officers) {
    if (std::string problem = validate(scenario); !problem.empty()) return problem;
    w = World{};
    // A new world must never inherit the previous city's derived parking or
    // lane occupancy, particularly while vehicles are being created.
    parking_ = std::make_shared<Parking>();
    plans_.clear();
    walled_ = false;
    taken_.clear();
    reserved_.clear();
    standing_.clear();
    stationaryLanes_.clear();
    w.individualOfficers = officers;
    w.scenario = scenario;
    w.seed = seed;
    Rng root{seed ^ 0x6d6574726f73696dull};
    for (auto& r : w.rng) r.state = root.next();

    const Tuning& tune = w.scenario.tuning;
    w.recoveryAnnual = tune.annualRecoveryBudget;
    w.recoveryFunds = w.recoveryAnnual / 4;
    w.materials = tune.materialsPerWeek * 2;
    for (const auto& c : scenario.contractors)
        w.contractors.push_back({c.name, c.crews, 0, 0, c.crews, c.productivity, c.roads, c.buildings, c.vehicles});

    if (!scenario.map.empty() && !scenario.layout) return "the map '" + scenario.map + "' of this city is not loaded";
    est::Establishment(*this).seed();
    buildMap();
    w.scenario.layout = nullptr; // the world now holds all of it
    createAgencies();
    createOfficials();
    for (auto& ag : w.agencies) {
        assignBranches(ag);
        for (int b = 0; b < kBranchCount; ++b) at(ag.command, b) = commandTarget(ag, static_cast<Branch>(b));
    }
    if (minds()) enableOfficers();
    createCivilians();
    createServices();
    est::Establishment(*this).found();
    settle();
    regionalFound();
    societyFound();
    lawFound();
    emergencyFound();
    w.today.day = 0;

    schedule(0, EventType::HourTick);
    schedule(kDay, EventType::DayTick);
    schedule(kDay * kDaysPerMonth, EventType::MonthTick);
    schedule(0, EventType::ShiftChange, 2);
    schedule(6 * kHour, EventType::ShiftChange, 0);
    log(LogCategory::System, 1, "The Office of the Director of Metropolitan Security opens in " + scenario.name + ".");
    return {};
}

std::string Simulation::rebuild(const World& from) {
    if (from.migratedFrom)
        return "this city was converted from a version " + std::to_string(from.migratedFrom) +
               " save, whose past ran under other rules and cannot be replayed";
    bool converted = false;
    for (const auto& c : from.commands) converted |= c.type == CommandType::EnableOfficers;
    if (std::string problem = create(from.scenario, from.seed, from.individualOfficers && !converted); !problem.empty())
        return problem;
    w.officerModel = from.officerModel;
    for (const auto& c : from.commands) {
        advanceTo(c.t);
        if (std::string refused = apply(c); !refused.empty()) return "replay refused a command: " + refused;
    }
    advanceTo(from.now);
    return {};
}

std::string Simulation::save() const {
    JsonWriter out;
    out.write(w);
    return std::move(out.out);
}

std::string Simulation::load(const std::string& text) {
    Json root;
    std::string error;
    if (!parseJson(text, root, error)) return "save file: " + error;
    const Json* version = root.find("save_version");
    if (!version || version->type != Json::Type::Int) return "not a Metropolitan Security save";
    if (version->integer < kOldestSaveVersion || version->integer > kSaveVersion)
        return "save version " + std::to_string(version->integer) + " is not supported by this build (expects " +
               std::to_string(kOldestSaveVersion) + " to " + std::to_string(kSaveVersion) + ")";
    const int from = static_cast<int>(version->integer);
    if (from < 4) widenOldSave(root);
    World loaded;
    JsonReader reader(root);
    reader.read(root, loaded);
    if (!reader.ok()) return "save file: " + reader.error;
    if (std::string problem = validate(loaded.scenario); !problem.empty()) return "save file: " + problem;
    const Json* individual = root.find("individual_officers");
    if (!individual) loaded.individualOfficers = !loaded.officers.empty(); // versions 1 and 2 did not say
    if (loaded.officers.size() != (loaded.individualOfficers ? loaded.people.size() : 0))
        return "save file: officers are missing";
    w = std::move(loaded);
    layRoads(w);
    stamp_.clear();
    walled_ = false;
    if (w.saveVersion >= 4) layoutParking();
    migrate(root);
    if (w.emergency.schema == 0) emergencyFound();
    return {};
}

/// Brings a world saved by an older build up to date. Development builds used version 2 for several formats, so each step looks
/// for its own data instead of trusting the number.
void Simulation::migrate(const Json& root) {
    const int from = w.saveVersion;
    if (from >= kSaveVersion) return;
    const Json* types = root.find("scenario")->find("incident_types");
    if (types && !types->items.empty() && !types->items[0].find("damage_cause")) {
        for (auto& t : w.scenario.incidentTypes)
            t.damageCause = t.key == "fire"                     ? "fire"
                            : t.key == "storm_damage"           ? "weather"
                            : t.key == "infrastructure_failure" ? "failure"
                                                                : "impact";
        // Version 1 knew how bad damage was but not where. Every open record gets a place; money, time and progress stay as they
        // were.
        for (auto& d : w.damages) {
            if (d.stage == RecoveryStage::Reopened) continue;
            if (d.incident != kNone)
                d.cause = static_cast<DamageCause>(indexOfName(kDamageCauseNames, def(at(w.incidents, d.incident)).damageCause));
            d.cell = kNone;
            if (d.kind == TargetKind::Prop) {
                const Edge& e = at(w.edges, d.target);
                double nearest = 1e18;
                for (int s = 0; s < kPropSlotCount; ++s) {
                    if (!hasProp(e, s)) continue;
                    const StreetPoint p = propPlace(w, e, s);
                    if (const double away = std::hypot(p.x - d.x, p.y - d.y); away < nearest) nearest = away, d.cell = s;
                }
            }
            const auto& body = w.scenario.damageModel.materials.of[idx(materialOf(d.kind, d.target))].toughness;
            shatter(d, physics::impulseFor(body, d.severity));
        }
        for (auto& b : w.buildings) b.sound = b.condition / std::max(0.02, openShare(TargetKind::Building, b.id));
        for (auto& b : w.buildings) b.sound = clamp01(b.sound), refreshTarget(TargetKind::Building, b.id);
        for (Id e = 0; e < sizeOf(w.edges); ++e) refreshTarget(TargetKind::Road, e);
    }
    const bool organised = root.find("oversight") != nullptr;
    if (from == 2) { // the branches numbered their additions independently; bring them to the joint numbering
        if (organised)
            for (auto& e : w.events)
                if (e.type == EventType::OfficerNext) e.type = EventType::VehicleServiced;
        const int shift = organised ? static_cast<int>(CommandType::SetStaffing) - static_cast<int>(CommandType::ReportImpact)
                          : root.find("officers") != nullptr ? 1
                                                             : 0;
        for (auto& c : w.commands)
            if (c.type >= CommandType::ReportImpact && c.type < CommandType::Count)
                c.type = static_cast<CommandType>(static_cast<int>(c.type) + shift);
    }
    if (!organised) adoptOrganisation();
    if (w.establishment.schema == 0) {
        // Conversion is not something that happened in the city, so it leaves no entries in its log.
        const auto entries = w.log;
        const auto seq = w.logSeq;
        est::Establishment(*this).upgrade();
        w.log = entries;
        w.logSeq = seq;
    }
    est::Establishment(*this).extendCatalogue();
    if (from < 4) settle();
    if (from < 5)
        for (const auto& m : w.movers) {
            if (!m.active || m.mode != TravelMode::Drive || m.stage != Stage::Network || m.step >= sizeOf(m.path)) continue;
            Edge& e = at(w.edges, at(m.path, m.step));
            if (e.kind == RoadKind::Water) continue;
            SimTime& next = e.trafficNext[e.from == m.node ? 0 : 1];
            next = std::max(next, m.leaves + kTrafficHeadway);
        }
    // Older builds booked outreach, recruitment drives and joint operations as training.
    // The historical total survives separately; it is not safe to invent a breakdown.
    if (from < 6)
        for (auto& ag : w.agencies) {
            ag.legacyTrainingLedger += ag.spentTraining;
            ag.spentTraining = 0;
        }
    // Existing movers finish the old interpolated stretch; new stretches get motion plans.
    // Recover each lane's latest active admission from its reserved release time.
    if (from < 7) {
        for (auto& e : w.edges) e.trafficTail = {kNone, kNone};
        for (Id id = 0; id < sizeOf(w.movers); ++id) {
            const auto& m = at(w.movers, id);
            if (!m.active || m.mode != TravelMode::Drive || m.stage != Stage::Network || m.step >= sizeOf(m.path)) continue;
            Edge& e = at(w.edges, at(m.path, m.step));
            if (e.kind == RoadKind::Water) continue;
            Id& tail = e.trafficTail[e.from == m.node ? 0 : 1];
            if (tail == kNone || at(w.movers, tail).leaves < m.leaves) tail = id;
        }
    }
    // Older versions booked the entire planned route at departure. Preserve historical
    // odometers and let existing trips finish without charging their distance twice.
    if (from < 8)
        for (auto& m : w.movers) m.distancePrepaid = true;
    // Older journeys retain their scheduled completion and motion. A v9
    // obstruction delay is assigned only on a newly admitted stretch.
    if (from < 9)
        for (auto& m : w.movers) m.obstructionDelay = 0;
    if (!w.migratedFrom) w.migratedFrom = from;
    w.saveVersion = kSaveVersion;
}

void Simulation::schedule(SimTime t, EventType type, Id a, Id b) {
    w.events.push_back({std::max(t, w.now), w.eventSeq++, type, a, b});
    std::push_heap(w.events.begin(), w.events.end(), later);
}

void Simulation::advanceTo(SimTime t) {
    while (!w.events.empty() && w.events.front().t <= t) {
        std::pop_heap(w.events.begin(), w.events.end(), later);
        const Event e = w.events.back();
        w.events.pop_back();
        w.now = e.t;
        ++w.eventsProcessed;
        process(e);
    }
    w.now = std::max(w.now, t);
}

void Simulation::process(const Event& e) {
    switch (e.type) {
    case EventType::HourTick:
        hourTick();
        break;
    case EventType::DayTick:
        dayTick();
        break;
    case EventType::MonthTick:
        monthTick();
        break;
    case EventType::ShiftChange:
        shiftChange();
        // The bootstrap shift at midnight (a = 2) does not repeat; the 06:00 one recurs every eight hours.
        if (e.a == 0) schedule(w.now + 8 * kHour, EventType::ShiftChange, 0);
        break;
    case EventType::CivilianNext:
        civilianNext(e.a, e.b);
        break;
    case EventType::MoverStep:
        moverStep(e.a, e.b);
        break;
    case EventType::IncidentReport:
        incidentReport(e.a);
        break;
    case EventType::IncidentUpdate:
        incidentUpdate(e.a);
        break;
    case EventType::RecoveryStep:
        recoveryStep(e.a, e.b);
        break;
    case EventType::VehicleDelivery:
        vehicleDelivery(e.a, e.b);
        break;
    case EventType::PatrolNext:
        patrolNext(e.a, e.b);
        break;
    case EventType::ServiceNext:
        serviceNext(static_cast<MoverKind>(e.b), e.a);
        break;
    case EventType::PersonRecovered:
        personRecovered(e.a);
        break;
    case EventType::CivilianRecovered:
        civilianRecovered(e.a);
        break;
    case EventType::OfficerNext:
        officerNext(e.a, e.b);
        break;
    case EventType::VehicleServiced:
        if (Vehicle& v = at(w.vehicles, e.a); v.status == VehicleStatus::Servicing) v.status = VehicleStatus::Available;
        break;
    case EventType::OfficerMoves:
        officerMoves(e.a);
        break;
    case EventType::CommandStep:
        commandStep(e.a);
        break;
    case EventType::FlightStep:
        flightStep(e.a, e.b);
        break;
    case EventType::TowNext:
        towNext(e.a);
        break;
    case EventType::AlarmStep:
        alarmStep(e.a);
        break;
    case EventType::CrashSettled:
        crashSettled(e.a);
        break;
    case EventType::SceneStep:
        sceneStep(e.a);
        break;
    case EventType::SearchStep:
        searchStep(e.a);
        break;
    case EventType::Breakdown:
        breakdown(e.a, e.b);
        break;
    case EventType::Arises:
        arises(e.a, e.b);
        break;
    case EventType::IndoorStep:
        indoorStep();
        break;
    case EventType::OperationStep:
        operationStep(e.a);
        break;
    case EventType::BeatStep:
        beatStep(e.a);
        break;
    case EventType::ClashPlanned:
        clashPlanned(e.a);
        break;
    case EventType::ClashStep:
        clashStep(e.a);
        break;
    case EventType::ContactStep:
        contactStep(e.a);
        break;
    case EventType::CrowdStep:
        crowdStep(e.a);
        break;
    case EventType::OffenceStep:
        offenceStep(e.a);
        break;
    case EventType::OffenceKnown:
        offenceKnown(e.a);
        break;
    case EventType::CustodyStep:
        custodyStep(e.a);
        break;
    case EventType::SupportStep:
        supportStep(e.a);
        break;
    case EventType::MissionStep:
        missionStep(e.a);
        break;
    case EventType::BattleStep:
        battleStep(e.a);
        break;
    case EventType::CareStep:
        careStep(e.a);
        break;
    case EventType::MeetingEnd:
        meetingEnd(e.a);
        break;
    case EventType::ErrandOver:
        if (at(w.civilians, e.a).state == CivilianState::Errand && soul(e.a).errand == Errand::Flee && !inContact(e.a))
            goHome(e.a);
        break;
    case EventType::NetworkActs:
        offend(static_cast<OffenceKind>(e.b), at(w.regional.networks, e.a).district, w.society.rng.range(0.2, 0.75), e.a);
        break;
    case EventType::AssemblyCalled:
        assemblyCalled(e.a, static_cast<Cause>(e.b));
        break;
    case EventType::WorksReturn:
    case EventType::Count:
        break;
    }
}

void Simulation::log(LogCategory c, int level, std::string text, Id agency, Id incident) {
    w.logHash = fnv1a(text, w.logHash);
    w.log.push_back({w.logSeq++, w.now, c, level, agency, incident, std::move(text)});
    if (w.log.size() > kLogKept * 2) w.log.erase(w.log.begin(), w.log.end() - static_cast<std::ptrdiff_t>(kLogKept));
}

void Simulation::hourTick() {
    incidentsHour();
    accountabilityHour();
    regionalHour();
    societyHour();
    lawHour();
    if (w.society.enabled && w.now - w.society.indoors >= kHour) schedule(w.now, EventType::IndoorStep);
    schedule(w.now + kHour, EventType::HourTick);
}

void Simulation::dayTick() {
    // Weather is a small Markov chain; storms and snow are short-lived.
    Rng& r = rng(Stream::World);
    if (r.chance(w.weather == Weather::Clear ? 0.35 : 0.6)) {
        const double u = r.uniform();
        const bool winter = (w.now / kDay) % kDaysPerYear < 80 || (w.now / kDay) % kDaysPerYear > 330;
        w.weather = u < 0.55   ? Weather::Clear
                    : u < 0.85 ? Weather::Rain
                    : u < 0.92 ? Weather::Storm
                    : winter   ? Weather::Snow
                               : Weather::Heat;
        if (w.weather == Weather::Storm) log(LogCategory::System, 1, "Severe storm warning issued for the region.");
    }

    for (const auto& p : w.people) // office hours of those who hold a post
        if (p.status == PersonStatus::Active && holdsPost(p))
            for (const SimTime t : {7 * kHour + p.id * 13 % 50 * kMinute, 17 * kHour + p.id * 17 % 80 * kMinute})
                schedule(w.now + t, EventType::OfficerMoves, p.id);
    for (auto& ag : w.agencies) {
        policyDay(ag);
        commandDay(ag);
        personnelDay(ag);
    }
    if (minds()) officersDay();
    officialsDay();
    est::Establishment(*this).day();
    investigationsDay();
    regionalDay();
    societyDay();
    lawDay();
    trafficDay();
    recoveryDay();
    economyDay();
    confidenceDay();
    requestsDay();
    oversightDay();
    jointOperationsDay();

    DayRecord& d = w.today;
    double confidence = 0, residents = 0;
    for (const auto& k : w.districts) {
        confidence += k.confidence * k.representedResidents;
        residents += k.representedResidents;
    }
    d.confidence = residents > 0 ? confidence / residents : 0;
    d.responseMinutes = w.todayResponses ? w.todayResponse / w.todayResponses / 60 : 0;
    d.recoveryFunds = w.recoveryFunds;
    for (const auto& x : w.damages) d.openDamage += x.stage != RecoveryStage::Reopened;
    for (const auto& e : w.edges) d.roadsClosed += e.closures > 0;
    for (const auto& ag : w.agencies) {
        d.personnel += headcount(ag);
        d.vehiclesReady += vehiclesReady(ag);
    }
    for (const auto& p : w.people)
        if (p.status < PersonStatus::Retired) d.morale += p.morale;
    d.morale /= std::max(1, d.personnel);
    w.days.push_back(d);
    w.today = {};
    w.today.day = static_cast<int>(w.now / kDay);
    w.todayResponse = 0;
    w.todayResponses = 0;
    schedule(w.now + kDay, EventType::DayTick);
}

void Simulation::monthTick() {
    economyMonth();
    oversightMonth();
    for (auto& ag : w.agencies) {
        personnelMonth(ag);
        commanderDecision(ag);
        est::Establishment(*this).month(ag);
        agencyMonth(ag);
    }
    if (minds()) // after every transfer between agencies
        for (auto& ag : w.agencies) officerMonth(ag);
    schedule(w.now + kDay * kDaysPerMonth, EventType::MonthTick);
}

std::string Simulation::apply(Command c) {
    c.t = w.now;
    const auto agencyOk = [&](Id i) { return i >= 0 && i < sizeOf(w.agencies); };
    const auto unit = [&] { return c.x >= 0 && c.x <= 1; }; // false for NaN as well
    // Observations, physics reports and internal appointments remain independent.
    // While personally attending a board the minister cannot make unrelated
    // executive decisions, but can examine evidence and appoint for that board.
    if (const Command* board = est::activeBoard(w)) {
        const auto directive = static_cast<est::Directive>(static_cast<int>(c.type));
        const bool evidence = directive == est::Directive::Interview || directive == est::Directive::CheckReferences ||
                              directive == est::Directive::CommissionAssessment;
        const bool sameBoard = c.a == board->a && evidence;
        const bool validBoard = board->a >= 0 && board->a < sizeOf(w.establishment.searches);
        const bool boardAppointment =
            c.type == CommandType::AppointLeader && validBoard && c.a == at(w.establishment.searches, board->a).agency;
        const bool physics = c.type == CommandType::ReportPhysicalDamage || c.type == CommandType::ReportImpact ||
                             c.type == CommandType::ReportInjury || directive == est::Directive::ReportImpact;
        const bool worldInput = physics || c.type == CommandType::TriggerIncident || c.type == CommandType::FocusOfficer;
        if (!sameBoard && !boardAppointment && !worldInput)
            return "the minister is attending an appointment board; wait until the scheduled two hours have elapsed";
    }
    if (est::Establishment establishment(*this); establishment.owns(c.type)) {
        if (std::string problem = establishment.apply(c); !problem.empty()) return problem;
        w.commands.push_back(c);
        return {};
    }
    const auto percent = [](double v) { return std::to_string(static_cast<int>(v * 100 + 0.5)) + "%"; };

    switch (c.type) {
    case CommandType::AppointLeader: {
        if (!agencyOk(c.a) || c.b < 0 || c.b >= sizeOf(at(w.agencies, c.a).positions)) return "unknown position";
        if (c.b != 0) return "the chief of the " + at(w.agencies, c.a).shortName + " chooses deputies and commanders";
        if (c.c < 0 || c.c >= sizeOf(w.officials)) return "unknown official";
        if (!at(w.officials, c.c).available) return at(w.officials, c.c).name + " is not available";
        if (at(at(w.agencies, c.a).positions, c.b).holder == c.c && !at(at(w.agencies, c.a).positions, c.b).acting)
            return at(w.officials, c.c).name + " already holds that post";
        if (std::string problem = est::Establishment(*this).prepareAppointment(at(w.agencies, c.a), c.b, c.c); !problem.empty())
            return problem;
        appoint(at(w.agencies, c.a), c.b, c.c, false);
        break;
    }
    case CommandType::DismissLeader: {
        if (!agencyOk(c.a) || c.b < 0 || c.b >= sizeOf(at(w.agencies, c.a).positions)) return "unknown position";
        if (c.b != 0) return "the chief of the " + at(w.agencies, c.a).shortName + " chooses deputies and commanders";
        if (at(at(w.agencies, c.a).positions, c.b).holder == kNone) return "that position is already vacant";
        vacate(at(w.agencies, c.a), c.b, "dismissed by the Director");
        break;
    }
    case CommandType::SetPolicy: {
        if (!agencyOk(c.a) || c.b < 0 || c.b >= kPolicyCount) return "unknown agency or policy";
        if (!unit()) return "a policy level must be between 0 and 1";
        Agency& ag = at(w.agencies, c.a);
        at(ag.directive, c.b) = c.x;
        log(LogCategory::Director, 1, "Directive to " + ag.shortName + ": " + kPolicyNames[c.b] + " set to " + percent(c.x) + ".",
            c.a);
        break;
    }
    case CommandType::SetPriority:
        if (c.a < 0 || c.a >= kPriorityCount) return "unknown priority";
        if (!unit()) return "a priority must be between 0 and 1";
        at(w.priorities, c.a) = c.x;
        log(LogCategory::Director, 1, std::string("Strategic priority ") + kPriorityNames[c.a] + " set to " + percent(c.x) + ".");
        break;
    case CommandType::SetBudgetShare: {
        if (!agencyOk(c.a)) return "unknown agency";
        if (!unit()) return "a budget share must be between 0 and 1";
        // The envelope is fixed: the other agencies absorb the difference in proportion to their shares.
        Agency& target = at(w.agencies, c.a);
        const double others = 1 - target.budgetShare;
        if (w.agencies.size() == 1) return "the only agency always receives the whole envelope";
        for (auto& ag : w.agencies)
            if (ag.id != c.a)
                ag.budgetShare =
                    others > 1e-9 ? ag.budgetShare / others * (1 - c.x) : (1 - c.x) / static_cast<double>(w.agencies.size() - 1);
        target.budgetShare = c.x;
        log(LogCategory::Director, 1, target.shortName + " now receives " + percent(c.x) + " of the security budget.", c.a);
        break;
    }
    case CommandType::AuthoriseReform: {
        if (!agencyOk(c.a) || c.b < 0 || c.b >= kReformCount) return "unknown agency or reform";
        if (std::string problem = startReform(at(w.agencies, c.a), static_cast<Reform>(c.b)); !problem.empty()) return problem;
        break;
    }
    case CommandType::SetCooperation:
        if (!agencyOk(c.a) || !agencyOk(c.b) || c.a == c.b) return "choose two different agencies";
        if (!unit()) return "cooperation must be between 0 and 1";
        at(at(w.agencies, c.a).cooperation, c.b) = at(at(w.agencies, c.b).cooperation, c.a) = c.x;
        log(LogCategory::Director, 1,
            "Cooperation agreement between " + at(w.agencies, c.a).shortName + " and " + at(w.agencies, c.b).shortName +
                " set to " + percent(c.x) + ".");
        break;
    case CommandType::DecideRequest: {
        if (c.a < 0 || c.a >= sizeOf(w.requests)) return "unknown request";
        if (!at(w.requests, c.a).open) return "that request is already settled";
        resolveRequest(at(w.requests, c.a), c.b != 0, "the Director");
        break;
    }
    case CommandType::ReviewInvestigation: {
        if (c.a < 0 || c.a >= sizeOf(w.investigations)) return "unknown investigation";
        Investigation& inv = at(w.investigations, c.a);
        if (inv.open) return "the investigation is still open";
        if (inv.reviewed) return "already reviewed";
        inv.reviewed = true;
        if (inv.accountability && inv.subjectAgency != kNone) {
            Agency& ag = at(w.agencies, inv.subjectAgency);
            ag.culture = clamp01(ag.culture + 0.01);
            ag.reputation = clamp01(ag.reputation + 0.01);
        }
        log(LogCategory::Director, 0, "The Director reviewed: " + inv.title + ".", inv.agency);
        break;
    }
    case CommandType::SetRecoveryBudget:
        if (!(c.x >= 0 && c.x <= 1e10)) return "the recovery budget must be between 0 and 10 billion";
        w.recoveryAnnual = c.x;
        log(LogCategory::Director, 1,
            "Annual infrastructure recovery budget set to " + std::to_string(static_cast<int64_t>(c.x)) + ".");
        break;
    case CommandType::PrioritiseDamage:
        if (c.a < 0 || c.a >= sizeOf(w.damages)) return "unknown damage record";
        at(w.damages, c.a).priority = c.b != 0 ? 1 : 0;
        log(LogCategory::Director, 0,
            at(w.damages, c.a).label +
                (c.b != 0 ? " moved to the front of the repair queue." : " returned to the normal repair queue."));
        break;
    case CommandType::ReportImpact:
    case CommandType::ReportPhysicalDamage: {
        if (c.a < 0 || c.a >= static_cast<Id>(TargetKind::Count)) return "unknown target kind";
        const auto kind = static_cast<TargetKind>(c.a);
        const Id count = kind == TargetKind::Building  ? sizeOf(w.buildings)
                         : kind == TargetKind::Vehicle ? sizeOf(w.vehicles)
                                                       : sizeOf(w.edges);
        if (c.b < 0 || c.b >= count) return "unknown target";
        const int cells = cellsOf(kind, c.b);
        if (c.c < kNone || (c.c != kNone && c.c >= cells)) return "unknown part of the target";
        if (kind == TargetKind::Prop && (cells == 0 || (c.c != kNone && !hasProp(at(w.edges, c.b), c.c))))
            return "there is no street furniture there";
        const bool blow = c.type == CommandType::ReportImpact;
        if (blow && !(c.x >= 0 && c.x <= 1e6)) return "an impulse must be between 0 and a million";
        if (!blow && !unit()) return "severity must be between 0 and 1";
        const Id record = blow ? addImpact(kind, c.b, c.x, c.c) : addDamage(kind, c.b, c.x, kNone, DamageCause::Impact, c.c);
        if (record == kNone) return "too slight to record, or already out of service";
        if (kind == TargetKind::Vehicle) // an idle crew stands down with its vehicle; a crew at an incident finishes first
            if (const Id u = at(w.vehicles, c.b).unit;
                u != kNone && at(w.units, u).incident == kNone && at(w.vehicles, c.b).status >= VehicleStatus::AwaitingRepair)
                standDown(u);
        break;
    }
    case CommandType::ReportInjury: {
        if (!unit()) return "severity must be between 0 and 1";
        if (std::string problem = hurtInStreet(c.a, c.x); !problem.empty()) return problem;
        break;
    }
    case CommandType::AdviseOfficial:
        if (c.a < 0 || c.a >= sizeOf(w.officials) || c.b < 0) return "unknown official or option";
        if (!(c.x >= -1 && c.x <= 1)) return "advice must be between -1 and 1";
        at(w.officials, c.a).adviceOption = c.b;
        at(w.officials, c.a).adviceBias = c.x;
        break;
    case CommandType::TriggerIncident: {
        if (c.a < 0 || c.a >= sizeOf(w.scenario.incidentTypes)) return "unknown incident type";
        if (c.b < 0 || c.b >= sizeOf(w.districts)) return "unknown district";
        if (at(w.scenario.incidentTypes, c.a).administrative) return "administrative matters arise only from agency conduct";
        if (!unit()) return "severity must be between 0 and 1";
        createIncident(c.a, c.b, c.x);
        break;
    }
    case CommandType::EnableOfficers:
        if (minds()) return "officers are already individual characters in this city";
        enableOfficers();
        log(LogCategory::System, 1, "Every officer in the city now has a character of their own.");
        break;
    case CommandType::FocusOfficer: {
        if (!minds()) return "this city has no individual officers";
        if (c.a < 0 || c.a >= sizeOf(w.people) || at(w.people, c.a).status >= PersonStatus::Retired) return "unknown officer";
        if (c.b != 0 && holdsPost(at(w.people, c.a))) return "leaders are advised as officials, not as officers";
        int followed = 0;
        for (const auto& o : w.officers) followed += o.focus;
        if (c.b != 0 && !officer(c.a).focus && followed >= kMostFocused)
            return "at most " + std::to_string(kMostFocused) + " officers can be followed at once";
        mind(c.a).focus = c.b != 0;
        break;
    }
    case CommandType::AdviseOfficer: {
        if (!minds()) return "this city has no individual officers";
        if (c.a < 0 || c.a >= sizeOf(w.people)) return "unknown officer";
        if (!officer(c.a).focus) return "only officers who are followed as important characters take advice";
        if (c.b < kNone || c.b >= static_cast<Id>(Activity::Count) || c.c < kNone || c.c >= static_cast<Id>(Approach::Count))
            return "unknown activity or approach";
        if (!(c.x >= -1 && c.x <= 1)) return "advice must be between -1 and 1";
        Officer& o = mind(c.a);
        o.adviceActivity = c.b;
        o.adviceApproach = c.c;
        o.adviceBias = c.x;
        o.adviceUntil = w.now + kDay;
        break;
    }
    case CommandType::SetStaffing: {
        if (!agencyOk(c.a) || c.b < 0 || c.b >= kBranchCount) return "unknown agency or branch";
        if (!(c.x >= 0 && c.x <= 0.9)) return "a branch can have between 0 and 90% of the members";
        // The other branches keep their proportions. Transfers and recruitment close the gaps over the following months.
        auto& staffing = at(w.agencies, c.a).staffing;
        const double others = 1 - at(staffing, c.b);
        for (int b = 0; b < kBranchCount; ++b)
            if (b != c.b) at(staffing, b) = others > 1e-9 ? at(staffing, b) / others * (1 - c.x) : (1 - c.x) / (kBranchCount - 1);
        at(staffing, c.b) = c.x;
        log(LogCategory::Director, 1,
            at(w.agencies, c.a).shortName + " will keep " + percent(c.x) + " of its members in " + kBranchNames[c.b] + ".", c.a);
        break;
    }
    case CommandType::SetStrength: {
        if (!agencyOk(c.a)) return "unknown agency";
        Agency& ag = at(w.agencies, c.a);
        const int least = std::max(3, 2 * sizeOf(ag.positions) - 3);
        if (c.b < least || c.b > 5000)
            return "the strength of the " + ag.shortName + " must be between " + std::to_string(least) + " and 5000";
        ag.authorisedStrength = c.b; // nobody is dismissed: a smaller agency shrinks as people leave
        log(LogCategory::Director, 1, "The authorised strength of the " + ag.shortName + " is now " + std::to_string(c.b) + ".",
            c.a);
        break;
    }
    case CommandType::SetOversightFunding:
        if (!unit()) return "oversight funding must be between 0 and 1";
        w.oversight.funding = c.x;
        log(LogCategory::Director, 1, "Funding of the " + w.scenario.oversightName + " set to " + percent(c.x) + ".");
        break;
    case CommandType::AnswerRecommendation: {
        if (c.a < 0 || c.a >= sizeOf(w.oversight.recommendations)) return "unknown recommendation";
        Recommendation& r = at(w.oversight.recommendations, c.a);
        if (r.status == AdviceStatus::Open) return "the agency has not answered yet";
        if (r.status != AdviceStatus::Rejected) return "that recommendation is already settled";
        settleRecommendation(r, c.b != 0 ? AdviceStatus::Ordered : AdviceStatus::Dropped);
        break;
    }
    case CommandType::SetProtocol:
        if (!agencyOk(c.a) || !agencyOk(c.b) || c.a == c.b) return "choose two different agencies";
        if (c.c < 0 || c.c >= sizeOf(w.scenario.incidentTypes) || at(w.scenario.incidentTypes, c.c).administrative)
            return "unknown incident type";
        setProtocol(c.a, c.b, c.c, "set by the Director");
        if (Official* o = chief(at(w.agencies, c.b))) {
            o->directorTrust = clamp01(o->directorTrust - 0.03);
            remember(*o, "mandate_lost", -0.3, 0.5);
        }
        break;
    case CommandType::SetProfile:
        if (c.a < 0 || c.a >= static_cast<Id>(Profile::Count)) return "unknown profile";
        if (!w.society.enabled) return "this city has no characters whose encounters could become more frequent";
        w.scenario.tuning.profile = static_cast<Profile>(c.a);
        break;
    case CommandType::BeginCampaign:
        if (std::string problem = beginCampaign(); !problem.empty()) return problem;
        break;
    case CommandType::OperationsSetting:
    case CommandType::OperationsDeploy:
    case CommandType::OperationsOrder:
    case CommandType::OperationsRequest:
        if (std::string problem = campaignCommand(c); !problem.empty()) return problem;
        break;
    case CommandType::CommandTogether:
        if (std::string problem = openTasking(); !problem.empty()) return problem;
        break;
    case CommandType::GroupMember:
    case CommandType::GroupTask:
        if (std::string problem = groupCommand(c); !problem.empty()) return problem;
        break;
    case CommandType::EstablishAirService:
        if (!agencyOk(c.a)) return "unknown agency";
        if (std::string problem = establishAir(c.a, c.b == 1); !problem.empty()) return problem;
        break;
    case CommandType::Count:
        return "unknown command";
    default:
        return "unknown command";
    }
    w.commands.push_back(c);
    return {};
}

} // namespace metro
