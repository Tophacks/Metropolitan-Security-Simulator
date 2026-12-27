// SPDX-License-Identifier: Apache-2.0
// Senior officials as professionals: who they are, how they present themselves, how a new chief is found, and what a change of
// leadership costs.
#include "Establishment/Establishment.h"
#include "World/Identity.h"

#include <algorithm>
#include <cmath>

namespace metro::est {

namespace {
constexpr int kInterviews = 3; ///< conversations a candidate accepts per search
constexpr double kAssessmentCost = 18000;
constexpr SimTime kDecideAfter = 60 * kDay; ///< then the deputy director's office settles an open post

constexpr const char* kJurisdictions[] = {"Eastmere Constabulary",
                                          "Port Callan Police",
                                          "Valecrest Provincial Service",
                                          "Northreach Rescue Service",
                                          "Aldermoor Institute for Public Safety",
                                          "Saltmarsh County Police",
                                          "Highfell Border Agency",
                                          "Lakeward Civil Protection",
                                          "Orchard Vale Police",
                                          "Stonebridge Transit Authority"};
constexpr const char* kSchools[] = {"Aldermoor Institute", "University of Eastmere", "Valecrest Staff College",
                                    "Harbour School of Government", "Northreach Technical University"};
constexpr const char* kDegrees[] = {"public administration", "criminology",       "law",
                                    "emergency management",  "finance and audit", "organisational psychology",
                                    "engineering",           "social policy"};
constexpr const char* kAspirations[] = {"to finish a career in this post", "to lead a larger service one day",
                                        "to write the standard others follow", "to hold public office later",
                                        "to leave a better institution than the one received"};
constexpr const char* kWrongs[] = {"a reprimand for late reporting of a complaint",
                                   "a finding that overtime was approved without records", "a settled grievance by a subordinate",
                                   "a warning about undeclared outside work"};

const char* phrase(const Evidence& v) {
    static constexpr const char* interview[] = {"struggled to give a concrete answer",
                                                "stayed general and avoided the difficult part", "gave a sound answer",
                                                "answered in detail and with examples", "gave a commanding, polished answer"};
    static constexpr const char* reference[] = {"would not recommend them on this point", "has reservations",
                                                "calls them dependable", "speaks warmly of them",
                                                "calls them the best they have worked with"};
    static constexpr const char* assessment[] = {"well below the norm for the grade", "below the norm for the grade",
                                                 "at the norm for the grade", "above the norm for the grade",
                                                 "well above the norm for the grade"};
    const double x = v.estimate;
    const size_t i = x < 0.36 ? 0 : x < 0.48 ? 1 : x < 0.62 ? 2 : x < 0.76 ? 3 : 4;
    return v.kind == EvidenceKind::Interview ? interview[i] : v.kind == EvidenceKind::Reference ? reference[i] : assessment[i];
}
std::string plain(const char* key) {
    std::string t = key;
    std::replace(t.begin(), t.end(), '_', ' ');
    return t;
}
} // namespace

std::string band(double v) {
    return v < 0.3 ? "very weak" : v < 0.45 ? "weak" : v < 0.6 ? "adequate" : v < 0.75 ? "good" : "strong";
}

double& Establishment::attribute(Attribute a, Id id) {
    Official& o = official(id);
    Profile& p = profile(id);
    switch (a) {
    case Attribute::Operational:
        return p.operational;
    case Attribute::Strategy:
        return p.strategy;
    case Attribute::Finance:
        return p.finance;
    case Attribute::Leadership:
        return o.leadership;
    case Attribute::Crisis:
        return o.crisis;
    case Attribute::Integrity:
        return o.integrity;
    case Attribute::Adaptability:
        return p.adaptability;
    case Attribute::Stability:
        return p.stability;
    case Attribute::Communication:
        return o.communication;
    case Attribute::Community:
        return p.community;
    case Attribute::Politics:
        return p.politics;
    case Attribute::Risk:
        return p.risk;
    case Attribute::Loyalty:
        return o.loyalty;
    default:
        return p.ambition;
    }
}

double Establishment::competence(Id id) {
    double sum = 0;
    for (int i = 0; i < kCompetences; ++i) sum += attribute(static_cast<Attribute>(i), id);
    return sum / kCompetences;
}

double Establishment::trust(Id a, Id b) const {
    if (a == kNo || b == kNo) return 0;
    for (const auto& r : at(w.officials, a).relations)
        if (r.other == b) return r.trust;
    return 0;
}
void Establishment::shiftTrust(Id a, Id b, double change) {
    if (a == kNo || b == kNo || a == b) return;
    auto& known = official(a).relations;
    for (auto& r : known)
        if (r.other == b) {
            r.trust = std::clamp(r.trust + change, -1.0, 1.0);
            return;
        }
    known.push_back({b, std::clamp(change, -1.0, 1.0)});
}

void Establishment::makeProfile(Id id) {
    if (sizeOf(e.profiles) <= id) e.profiles.resize(static_cast<size_t>(id) + 1);
    Rng& r = e.people;
    Official& o = official(id);
    Profile p;
    p.ambition = clamp01(r.normal(0.5, 0.2));
    p.risk = clamp01(r.normal(0.5, 0.2));
    e.profiles[static_cast<size_t>(id)] = p;

    // Abilities trade off: the average lies in a narrow band, and everybody has marked strengths and weaknesses. Nobody is best
    // at everything. Integrity comes from the person and is only nudged.
    std::array<Attribute, 10> skills{
        Attribute::Operational,  Attribute::Strategy,  Attribute::Finance,       Attribute::Leadership, Attribute::Crisis,
        Attribute::Adaptability, Attribute::Stability, Attribute::Communication, Attribute::Community,  Attribute::Politics};
    const double mean = std::clamp(r.normal(0.55, 0.035), 0.46, 0.64) + std::clamp(0.004 * (o.experience - 15), -0.05, 0.05);
    std::array<double, 10> v{};
    for (double& x : v) x = r.normal(0, 0.06);
    for (size_t i = 0; i < 4; ++i) { // the first two after shuffling become strengths, the next two weaknesses
        std::swap(skills[i], skills[i + static_cast<size_t>(r.index(static_cast<int>(10 - i)))]);
        v[i] += (i < 2 ? 1 : -1) * r.range(0.17, 0.28);
    }
    double shift = 0;
    for (double x : v) shift += x / 10;
    for (size_t i = 0; i < 10; ++i) attribute(skills[i], id) = std::clamp(mean + v[i] - shift, 0.08, 0.97);

    Profile& q = profile(id);
    const auto& t = o.traits;
    std::array<double, kPhilosophies> leaning{q.finance + 0.5 * t[1] - 0.6 * q.risk, 0.8 * q.ambition + 0.7 * q.risk - 0.35,
                                              q.community + 0.5 * t[3] - 0.3,        t[0] + 0.5 * o.integrity - 0.3,
                                              o.loyalty + 0.5 * (1 - t[0]) - 0.3,    0.6 * o.crisis + 0.7 * q.operational - 0.3};
    for (double& x : leaning) x += r.normal(0, 0.14);
    q.philosophy = static_cast<Philosophy>(std::max_element(leaning.begin(), leaning.end()) - leaning.begin());
    q.candour = clamp01(r.normal(0.25 + 0.65 * o.integrity - 0.25 * q.ambition, 0.1));
    q.origin =
        o.agency == kNo ? kJurisdictions[r.index(static_cast<int>(std::size(kJurisdictions)))] : at(w.agencies, o.agency).name;
    q.proposal = facts(q.philosophy).pledge;
    q.aspiration = kAspirations[r.index(static_cast<int>(std::size(kAspirations)))];
    q.salary = std::round((92000 + 2300 * o.experience + 120000 * (competence(id) - 0.5) + 26000 * q.ambition) / 500) * 500;

    const char* degree = kDegrees[r.index(static_cast<int>(std::size(kDegrees)))];
    const char* school = kSchools[r.index(static_cast<int>(std::size(kSchools)))];
    q.education.push_back(std::string("Degree in ") + degree + ", " + school);
    if (r.chance(0.25 + 0.5 * q.strategy))
        q.education.push_back(std::string("Senior command course, ") + kSchools[r.index(static_cast<int>(std::size(kSchools)))]);
    if (r.chance(0.5 * q.finance)) q.education.push_back("Certificate in public finance");
    const int years = std::max(3, static_cast<int>(o.experience));
    const int early = r.between(years / 3, years / 2 + 1);
    const std::string base = q.origin;
    const std::string elsewhere = r.chance(0.4) ? kJurisdictions[r.index(static_cast<int>(std::size(kJurisdictions)))] : base;
    q.employment.push_back(std::to_string(early) + " years in front-line and supervisory posts, " + elsewhere);
    const char* post = q.finance > 0.62       ? "head of resources"
                       : q.community > 0.62   ? "head of neighbourhood programmes"
                       : q.operational > 0.62 ? "operations commander"
                                              : "staff and command posts";
    q.employment.push_back(std::to_string(std::max(1, years - early)) + " years as " + post + ", " + base);
    if (r.chance(0.08 + 0.7 * std::max(0.0, 0.85 - o.integrity))) {
        const char* wrong = kWrongs[r.index(static_cast<int>(std::size(kWrongs)))];
        q.discipline.push_back({wrong, r.chance(q.candour)});
    }
}

Id Establishment::createOutsider() {
    Rng& r = e.people;
    Official o;
    o.id = sizeOf(w.officials);
    o.name = makeName(r);
    o.experience = r.range(12, 32);
    o.integrity = clamp01(r.normal(0.79, 0.1));
    o.loyalty = clamp01(r.normal(0.5, 0.17));
    for (double& t : o.traits) t = clamp01(r.normal(0.5, 0.17));
    for (double& x : o.preferences) x = clamp01(r.normal(0.52, 0.18));
    w.officials.push_back(o);
    makeProfile(o.id);
    official(o.id).career.push_back("Senior post at " + profile(o.id).origin);
    return o.id;
}

Measure Establishment::weakest(const Scores& scores) const {
    return static_cast<Measure>(std::min_element(scores.begin(), scores.end()) - scores.begin());
}

Id Establishment::openSearch(Agency& ag) {
    for (const auto& q : e.searches)
        if (q.open && q.agency == ag.id) return q.id;
    Search q;
    q.id = sizeOf(e.searches);
    q.agency = ag.id;
    q.opened = w.now;
    const auto enter = [&](Id id, std::string source) {
        Candidacy c;
        c.official = id;
        c.source = std::move(source);
        // Not every pitch is sincere: a less candid candidate promises what the panel seems to want.
        if (!e.people.chance(0.35 + 0.65 * profile(id).candour))
            profile(id).proposal = facts(static_cast<Philosophy>(e.people.index(kPhilosophies))).pledge;
        addRecord(c, ag);
        q.candidates.push_back(std::move(c));
    };
    // Inside the agency, then colleagues elsewhere in the city who want to move up, then other jurisdictions and institutions.
    std::vector<std::pair<double, Id>> inside, near;
    for (const auto& o : w.officials) {
        if (!o.available || o.person == kNo || at(w.people, o.person).status != PersonStatus::Active ||
            o.id == ag.positions[0].holder)
            continue;
        if (at(w.people, o.person).ageYears >= 56) continue; // too close to a pension to start a term as chief
        const double standing = o.experience + 20 * at(e.profiles, o.id).ambition;
        if (o.agency == ag.id) {
            inside.push_back({-standing, o.id});
        } else {
            const Position* post = nullptr;
            for (const auto& p : at(w.agencies, o.agency).positions)
                if (p.holder == o.id) post = &p;
            const bool chief = post && post == at(w.agencies, o.agency).positions.data();
            if (at(e.profiles, o.id).ambition > (chief ? 0.75 : 0.55)) near.push_back({-standing, o.id});
        }
    }
    std::sort(inside.begin(), inside.end());
    std::sort(near.begin(), near.end());
    for (size_t i = 0; i < std::min<size_t>(3, inside.size()); ++i) enter(inside[i].second, "internal applicant");
    for (size_t i = 0; i < std::min<size_t>(2, near.size()); ++i)
        enter(near[i].second, "applicant from the " + at(w.agencies, official(near[i].second).agency).shortName);
    for (int i = 0; i < 3; ++i) {
        const Id id = createOutsider();
        enter(id, "applicant from " + profile(id).origin);
    }
    s.log(LogCategory::Leadership, 1,
          "The search for the next chief of the " + ag.shortName + " opens with " + std::to_string(q.candidates.size()) +
              " candidates.",
          ag.id);
    e.searches.push_back(std::move(q));
    return e.searches.back().id;
}

/// What the files say: results of places the candidate has led, which owe as much to circumstances as to the candidate.
void Establishment::addRecord(Candidacy& c, const Agency& ag) {
    Evidence v;
    v.kind = EvidenceKind::Record;
    v.t = w.now;
    v.source = "public record";
    const Id id = c.official;
    if (official(id).person == kNo) {
        Rng& r = e.people;
        const double luck = r.normal(0, 0.16);
        v.estimate = clamp01(competence(id) + luck);
        v.spread = 0.2;
        v.topic = Attribute::Leadership;
        const char* trend = v.estimate > 0.62   ? "improved on most published measures"
                            : v.estimate > 0.48 ? "held steady"
                                                : "declined on several published measures";
        v.text = "The organisation last led by the candidate " + std::string(trend) + " during that time.";
        c.evidence.push_back(v);
        return;
    }
    for (const auto& i : e.agencies)
        for (const auto& t : i.chiefs) {
            if (t.official != id || (t.to >= 0 ? t.to : w.now) - t.from < 90 * kDay) continue;
            const Scores& end = t.to >= 0 ? t.end : i.scores;
            double change = 0;
            for (size_t k = 0; k < end.size(); ++k) change += (end[k] - t.start[k]) / kMeasures;
            v.estimate = clamp01(0.55 + 3 * change);
            v.text = std::string("Has led a service in this city; its overall results ") +
                     (change > 0.02    ? "improved"
                      : change < -0.02 ? "worsened"
                                       : "stayed level") +
                     ".";
            c.evidence.push_back(v);
        }
    for (const auto& d : e.divisions) {
        if (d.commander != id || d.calls < 5) continue;
        v.estimate = clamp01(0.3 + 0.6 * d.successes / std::max(1, d.calls));
        v.topic = Attribute::Operational;
        v.text = "Commands " + d.name + ": " + std::to_string(d.successes) + " of " + std::to_string(d.calls) +
                 " supported incidents ended well.";
        c.evidence.push_back(v);
    }
    if (c.evidence.empty()) {
        v.text = "No independent command on record; long service in the " +
                 (official(id).agency == kNo ? ag.shortName : at(w.agencies, official(id).agency).shortName) + ".";
        v.spread = 0.3;
        c.evidence.push_back(v);
    }
}

std::string Establishment::interview(Search& q, Candidacy& c, Attribute topic) {
    int held = 0;
    for (const auto& v : c.evidence) {
        held += v.kind == EvidenceKind::Interview;
        if (v.kind == EvidenceKind::Interview && v.topic == topic) return "that subject has already been discussed";
    }
    if (held >= kInterviews) return "the candidate has given all the interviews agreed";
    Rng& r = e.people;
    Profile& p = profile(c.official);
    Official& o = official(c.official);
    Evidence v;
    v.kind = EvidenceKind::Interview;
    v.topic = topic;
    v.t = w.now;
    v.source = "interview";
    // Articulate, less candid people sound better than they are.
    const double gloss = (1 - p.candour) * (0.15 + 0.35 * o.communication) - 0.06;
    v.estimate = clamp01(attribute(topic, c.official) + gloss + r.normal(0, 0.1));
    v.spread = 0.2;
    v.text = "Asked about " + plain(kAttributeNames[static_cast<int>(topic)]) + ", " + o.name + " " + phrase(v) + ".";
    if (topic == Attribute::Strategy || held == 0) {
        // The candidate's reading of the agency's main problem may be mistaken.
        const Scores& now = at(e.agencies, q.agency).scores;
        const bool right = r.chance(0.2 + 0.8 * p.strategy);
        const Measure claimed = right ? weakest(now) : static_cast<Measure>(r.index(kMeasures));
        v.text += " Names " + plain(kMeasureNames[static_cast<int>(claimed)]) + " as the agency's main problem.";
    }
    if (topic == Attribute::Integrity)
        for (const auto& d : p.discipline)
            if (d.disclosed) v.text += " Disclosed " + d.text + ".";
    c.evidence.push_back(std::move(v));
    return {};
}

void Establishment::references(Candidacy& c) {
    Rng& r = e.people;
    const Profile p = profile(c.official);
    static constexpr const char* who[] = {"a former superior", "a former subordinate", "a partner organisation"};
    static constexpr Attribute about[] = {Attribute::Operational, Attribute::Leadership, Attribute::Community,
                                          Attribute::Finance,     Attribute::Stability,  Attribute::Integrity};
    for (int i = 0; i < 3; ++i) {
        Evidence v;
        v.kind = EvidenceKind::Reference;
        v.t = w.now;
        v.topic = about[r.index(static_cast<int>(std::size(about)))];
        v.source = who[i];
        // Politically able candidates choose their referees well; subordinates speak more freely.
        const double favour = i == 1 ? r.normal(0, 0.08) : r.normal(0.05 + 0.12 * p.politics, 0.08);
        v.estimate = clamp01(attribute(v.topic, c.official) + favour);
        v.spread = 0.17;
        v.text = "On " + plain(kAttributeNames[static_cast<int>(v.topic)]) + ", " + v.source + " " + phrase(v) + ".";
        c.evidence.push_back(std::move(v));
    }
    for (const auto& d : p.discipline)
        if (!d.disclosed && r.chance(0.65)) {
            Evidence v;
            v.kind = EvidenceKind::Reference;
            v.t = w.now;
            v.topic = Attribute::Integrity;
            v.estimate = 0.3;
            v.source = "a former employer";
            v.text = "The former employer mentions " + d.text + ", which the candidate had not disclosed.";
            c.evidence.push_back(std::move(v));
        }
}

void Establishment::assess(Candidacy& c) {
    Rng& r = e.people;
    std::array<Attribute, kCompetences> all{};
    for (int i = 0; i < kCompetences; ++i) at(all, i) = static_cast<Attribute>(i);
    for (int i = 0; i < 4; ++i) {
        std::swap(at(all, i), at(all, i + r.index(kCompetences - i)));
        Evidence v;
        v.kind = EvidenceKind::Assessment;
        v.t = w.now;
        v.topic = at(all, i);
        v.source = "assessment centre";
        v.estimate = clamp01(attribute(v.topic, c.official) + r.normal(0, 0.07));
        v.spread = 0.09;
        v.text = "Exercises put " + plain(kAttributeNames[static_cast<int>(v.topic)]) + " " + phrase(v) + ".";
        c.evidence.push_back(std::move(v));
    }
}

void Establishment::searchesDay() {
    for (auto& ag : w.agencies) { // a post without a substantive holder is advertised without being asked
        const Position& p = ag.positions[0];
        if ((p.holder == kNo || p.acting) && w.now - p.since >= 2 * kDay) openSearch(ag);
    }
    for (Id k = 0; k < sizeOf(e.searches); ++k) {
        if (!at(e.searches, k).open) continue;
        Agency& ag = at(w.agencies, at(e.searches, k).agency);
        const SimTime age = w.now - at(e.searches, k).opened;
        for (auto& c : at(e.searches, k).candidates) {
            if (c.withdrawn) continue;
            const Official& o = official(c.official);
            const bool gone = !o.available || (o.person != kNo && at(w.people, o.person).status >= PersonStatus::Retired);
            // Good outside candidates do not wait for ever.
            if (gone || (o.person == kNo && age > 25 * kDay && e.people.chance(0.01 + 0.015 * profile(c.official).ambition))) {
                c.withdrawn = true;
                if (!gone)
                    s.log(LogCategory::Leadership, 0,
                          o.name + " withdraws from the search for a chief of the " + ag.shortName + ".", ag.id);
            }
        }
        if (age < kDecideAfter) continue;
        const Position& p = ag.positions[0];
        if (p.holder != kNo && !p.acting) { // the Director looked at the market and kept the chief
            at(e.searches, k).open = false;
            at(e.searches, k).closed = w.now;
            for (const auto& c : at(e.searches, k).candidates)
                if (official(c.official).person == kNo) official(c.official).available = false;
            continue;
        }
        // Nobody was chosen: the deputy director's office decides on a hurried reading of the files.
        Id best = kNo;
        double score = -1;
        for (const auto& c : at(e.searches, k).candidates) {
            if (c.withdrawn) continue;
            const double x = competence(c.official) + e.people.normal(0, 0.12);
            if (x > score) score = x, best = c.official;
        }
        if (best == kNo) {
            at(e.searches, k).open = false;
            at(e.searches, k).closed = w.now;
            continue;
        }
        if (prepareAppointment(ag, 0, best).empty()) {
            s.log(LogCategory::Leadership, 1,
                  "With no decision by the Director, the deputy director's office fills the post of chief of the " +
                      ag.shortName + ".",
                  ag.id);
            s.appoint(ag, 0, best, false);
        }
    }
}

std::string Establishment::prepareAppointment(Agency& ag, int position, Id id) {
    if (position != 0) return "the chief of the " + ag.shortName + " chooses deputies and commanders";
    Official& o = official(id);
    if (!o.available) return o.name + " is not available";
    if (o.person != kNo && at(w.people, o.person).status >= PersonStatus::Retired) return o.name + " has left the service";
    if (o.person == kNo) { // an outsider joins the agency's staff
        bool listed = false;
        for (const auto& q : e.searches)
            if (q.open && q.agency == ag.id)
                for (const auto& c : q.candidates) listed |= c.official == id && !c.withdrawn;
        if (!listed) return o.name + " is not a candidate for this post";
        const std::string name = o.name;
        const Id person = s.createPerson(ag, 34 + o.experience * 0.75, o.experience, 3);
        Person& p = at(w.people, person);
        p.name = name;
        p.integrity = o.integrity;
        p.official = id;
        o.person = person;
        ag.balance -= 35000; // search and relocation
        institution(ag).turnover += 35000;
    }
    return {};
}

void Establishment::appointed(Agency& ag, int position, Id id, bool acting) {
    if (e.schema == 0) return;
    for (auto& d : e.divisions) // in a small agency a district commander may lead a division as well
        if (s.holdsPost(at(w.people, official(id).person)) && d.commander == id && d.status != DivisionStatus::Dissolved) {
            d.commander = kNo;
            note(d, official(id).name + " leaves the command for a higher post");
        }
    if (s.holdsPost(at(w.people, official(id).person))) leave(official(id).person);
    Institution& i = institution(ag);
    if (position != 0) {
        i.stability = clamp01(i.stability - 0.02 * weight(at(ag.positions, position)));
        return;
    }
    if (!i.chiefs.empty() && i.chiefs.back().to < 0) {
        i.chiefs.back().to = w.now;
        i.chiefs.back().end = i.scores;
    }
    i.chiefs.push_back({id, w.now, -1, acting, acting ? "acting" : "appointed", i.scores, {}});
    i.goal = -1;
    const Profile& p = profile(id);
    if (!acting) {
        // Change is disruptive in proportion to how foreign the new chief's way of working is; an heir apparent softens it.
        const double foreign = 1 - at(i.ethos, static_cast<Id>(p.philosophy));
        i.stability = clamp01(i.stability - (0.05 + 0.13 * foreign) * (i.successor == id ? 0.45 : 1));
        const double settling = p.salary * 0.1;
        ag.balance -= settling;
        i.turnover += settling;
        official(id).directorTrust = std::max(official(id).directorTrust, 0.6);
        for (auto& q : e.searches) {
            if (!q.open || q.agency != ag.id) continue;
            q.open = false;
            q.closed = w.now;
            q.appointed = id;
            for (const auto& c : q.candidates) {
                if (c.official == id) continue;
                Official& o = official(c.official);
                if (o.person == kNo) {
                    o.available = false;        // back to their own careers
                } else if (o.agency == ag.id) { // the colleague who was passed over
                    const double hurtPride = 0.15 + 0.35 * profile(c.official).ambition;
                    shiftTrust(c.official, id, -hurtPride);
                    profile(c.official).grievance = clamp01(profile(c.official).grievance + 0.5 * hurtPride);
                    s.remember(o, "passed_over", -0.4, 0.6);
                }
            }
        }
    }
    i.successor = i.successor == id ? kNo : i.successor;
}

void Establishment::letGo(Id id, const std::string& why) {
    Official& o = official(id);
    o.available = false;
    if (o.person == kNo) return;
    Person& p = at(w.people, o.person);
    if (p.status >= PersonStatus::Retired) return;
    s.leaveCrew(p.id);
    p.status = PersonStatus::Resigned;
    s.leaveService(p);
    Agency& ag = at(w.agencies, p.agency);
    ++ag.stats.left;
    ++ag.monthStats.left;
    o.career.push_back(stamp() + "left the service (" + why + ")");
}

void Establishment::left(Agency& ag, int position, Id id, const std::string& why) {
    if (e.schema == 0) return;
    Institution& i = institution(ag);
    if (position != 0) return;
    const bool acting = !i.chiefs.empty() && i.chiefs.back().acting;
    if (!i.chiefs.empty() && i.chiefs.back().to < 0) {
        i.chiefs.back().to = w.now;
        i.chiefs.back().end = i.scores;
        i.chiefs.back().why = why;
    }
    if (acting) return;
    const bool pushed = why == "dismissed by the Director" || why == "replaced";
    i.stability = clamp01(i.stability - (pushed ? 0.14 : 0.08));
    if (pushed) {
        const double severance = profile(id).salary * 0.5;
        ag.balance -= severance;
        i.turnover += severance;
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status < PersonStatus::Retired) p.morale = clamp01(p.morale - 0.02);
        s.log(LogCategory::Leadership, 1,
              "The " + ag.shortName + " pays severance to " + official(id).name +
                  "; projects pause until a successor settles in.",
              ag.id);
        letGo(id, why);
    }
}

int Establishment::resourcesPost(const Agency& ag) const {
    for (int k = 1; k < sizeOf(ag.positions); ++k)
        if (at(ag.positions, k).role == PostRole::Deputy &&
            at(ag.positions, k).branches >> static_cast<int>(Branch::Administration) & 1)
            return k;
    return -1;
}

Id Establishment::chooseHolder(const Agency& ag, int position) {
    const Position& post = at(ag.positions, position);
    const Id chief = ag.positions[0].holder;
    // A chief sees colleagues through judgement, loyalty and shared ideas. Weak integrity or nerves put loyalty before ability.
    // Regional succession models the chief's ability to assess management competence, not just loyalty or shared outlook.
    // Legacy cities retain their earlier selection rule.
    const double merit = w.regional.enabled ? official(chief).leadership * official(chief).integrity : 0;
    const double fog = 0.2 * (1 - profile(chief).strategy) * (1 - 0.7 * merit);
    const double loyal = 0.5 * (1 - official(chief).integrity) + 0.35 * (1 - profile(chief).stability);
    const bool field = post.branches >> static_cast<int>(Branch::Patrol) & 1;
    Id best = kNo;
    double score = -1e9;
    for (Id id = 0; id < sizeOf(w.officials); ++id) {
        const Official& o = official(id);
        if (!o.available || o.agency != ag.id || o.person == kNo || at(w.people, o.person).status != PersonStatus::Active)
            continue;
        bool busy = false, removed = false;
        for (const auto& p : ag.positions) busy |= &p != &post && p.holder == id && p.role <= post.role;
        for (const auto& m : o.memories) removed |= m.kind == "left_office";
        if (busy) continue;
        const double job = field ? 0.5 * profile(id).operational + 0.5 * o.crisis : 0.6 * profile(id).finance + 0.4 * o.integrity;
        const double x = 0.5 * job + (0.5 + 0.9 * merit) * o.leadership + e.plans.normal(0, 0.03 + fog) +
                         loyal * (0.6 * o.loyalty + 0.6 * trust(chief, id)) +
                         (profile(id).philosophy == profile(chief).philosophy ? 0.08 : 0) - (removed ? 5 : 0);
        if (x > score) score = x, best = id;
    }
    if (best != kNo) shiftTrust(best, chief, 0.3);
    return best;
}

std::string Establishment::apply(const Command& c) {
    const auto findCandidate = [&]() -> Candidacy* {
        if (c.a < 0 || c.a >= sizeOf(e.searches) || !at(e.searches, c.a).open) return nullptr;
        for (auto& x : at(e.searches, c.a).candidates)
            if (x.official == c.b && !x.withdrawn) return &x;
        return nullptr;
    };
    const auto agencyOk = [&] { return c.a >= 0 && c.a < sizeOf(w.agencies); };
    switch (static_cast<Directive>(static_cast<int>(c.type))) {
    case Directive::AttendBoard: {
        if (c.a < 0 || c.a >= sizeOf(e.searches) || !at(e.searches, c.a).open) return "unknown or closed appointment board";
        if (activeBoard(w)) return "the minister is already attending a board";
        const Search& q = at(e.searches, c.a);
        const std::string office = at(w.agencies, q.agency).shortName;
        s.log(LogCategory::Director, 1,
              "The minister attends the appointment board of the " + office +
                  " for two hours; the vice-minister handles other routine business.",
              q.agency);
        return {};
    }
    case Directive::OpenSearch: {
        if (!agencyOk()) return "unknown agency";
        for (const auto& q : e.searches)
            if (q.open && q.agency == c.a) return "a search for that agency is already open";
        openSearch(at(w.agencies, c.a));
        return {};
    }
    case Directive::Interview: {
        Candidacy* x = findCandidate();
        if (!x) return "unknown candidate or closed search";
        if (c.c < 0 || c.c >= kAttributes) return "unknown interview subject";
        return interview(at(e.searches, c.a), *x, static_cast<Attribute>(c.c));
    }
    case Directive::CheckReferences: {
        Candidacy* x = findCandidate();
        if (!x) return "unknown candidate or closed search";
        for (const auto& v : x->evidence)
            if (v.kind == EvidenceKind::Reference) return "the references have already been taken up";
        references(*x);
        return {};
    }
    case Directive::CommissionAssessment: {
        Candidacy* x = findCandidate();
        if (!x) return "unknown candidate or closed search";
        for (const auto& v : x->evidence)
            if (v.kind == EvidenceKind::Assessment) return "the candidate has already been assessed";
        Agency& ag = at(w.agencies, at(e.searches, c.a).agency);
        ag.balance -= kAssessmentCost;
        institution(ag).turnover += kAssessmentCost;
        assess(*x);
        return {};
    }
    case Directive::AnswerConcern:
        if (c.a < 0 || c.a >= sizeOf(e.concerns)) return "unknown concern";
        if (c.b != 0 && c.b != 1) return "answer with 1 to accept or 0 to insist";
        return answer(at(e.concerns, c.a), c.b == 1, "the Director");
    case Directive::EvaluateChief: {
        if (!agencyOk()) return "unknown agency";
        if (!(c.x >= 0 && c.x <= 1)) return "a rating must be between 0 and 1";
        Agency& ag = at(w.agencies, c.a);
        const Id chief = ag.positions[0].holder;
        if (chief == kNo) return "the post is vacant";
        for (const auto& m : official(chief).memories)
            if (m.kind == "evaluated" && w.now - m.t < 90 * kDay) return "the chief was evaluated within the last three months";
        // A rating is believed when it matches the results. An unearned one, high or low, costs respect.
        const Scores& now = institution(ag).scores;
        double deserved = 0;
        for (double v : now) deserved += v / kMeasures;
        const double gap = c.x - deserved;
        official(chief).directorTrust = clamp01(official(chief).directorTrust + 0.12 - 0.5 * std::abs(gap));
        profile(chief).grievance = clamp01(profile(chief).grievance + (gap < 0 ? -0.6 * gap : -0.05));
        s.remember(official(chief), "evaluated", std::clamp(2 * (c.x - 0.5), -0.8, 0.8), 0.6);
        s.log(LogCategory::Director, 1,
              "The Director evaluates " + official(chief).name + ", chief of the " + ag.shortName + ": " + band(c.x) + ".",
              ag.id);
        return {};
    }
    case Directive::CommissionReview: {
        if (!agencyOk()) return "unknown agency";
        Agency& ag = at(w.agencies, c.a);
        const auto& past = institution(ag).reviews;
        if (!past.empty() && w.now - past.back().t < 60 * kDay) return "that agency was reviewed within the last two months";
        ag.balance -= 30000;
        annualReview(ag, true);
        return {};
    }
    case Directive::ReportImpact:
        return impact(c.a, c.b, c.x);
    default:
        return "unknown command";
    }
}

CommandType commandByName(std::string_view name) {
    if (const int i = indexOfName(kCommandNames, name); i >= 0) return static_cast<CommandType>(i);
    if (const int i = indexOfName(kDirectiveNames, name); i >= 0) return static_cast<CommandType>(64 + i);
    return CommandType::Count;
}
const char* commandName(CommandType type) {
    const int i = static_cast<int>(type);
    if (i >= 0 && i < static_cast<int>(CommandType::Count)) return kCommandNames[i];
    if (i >= 64 && i < static_cast<int>(Directive::End)) return kDirectiveNames[i - 64];
    return "unknown";
}

} // namespace metro::est
