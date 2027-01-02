// SPDX-License-Identifier: Apache-2.0
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace metro {

namespace {
template <class T> bool hasKey(const std::vector<T>& v, const std::string& key) {
    for (const auto& e : v)
        if (e.key == key) return true;
    return false;
}

std::string validateOrganisation(const AgencyDef& a, const Scenario& s) {
    const OrganisationDef& o = a.organisation;
    if (indexOfName(kAgencyTierNames, o.tier) < 0) return "has unknown tier '" + o.tier + "'";
    std::array<int, kBranchCount> divisions{};
    const auto unknown = [](const std::vector<std::string>& branches) -> std::string {
        if (branches.empty()) return "has a post without branches";
        for (const auto& b : branches)
            if (indexOfName(kBranchNames, b) < 0) return "has unknown branch '" + b + "'";
        return {};
    };
    for (const auto& d : o.deputies) {
        if (d.title.empty()) return "has a deputy without a title";
        if (std::string problem = unknown(d.branches); !problem.empty()) return problem;
    }
    for (const auto& d : o.divisions) {
        if (d.name.empty()) return "has a division without a name";
        if (std::string problem = unknown(d.branches); !problem.empty()) return problem;
        for (const auto& b : d.branches)
            if (++divisions[static_cast<size_t>(indexOfName(kBranchNames, b))] > 1)
                return "has two divisions for branch '" + b + "'";
    }
    for (const auto& d : o.districts)
        if (!hasKey(s.districts, d.district)) return "has a command in unknown district '" + d.district + "'";
    double staffing = 0;
    for (const auto& b : o.staffing) {
        if (indexOfName(kBranchNames, b.first) < 0) return "has unknown branch '" + b.first + "'";
        if (!(b.second >= 0)) return "has a negative share for branch '" + b.first + "'";
        staffing += b.second;
    }
    if (!o.staffing.empty() && !(staffing > 0)) return "needs at least one branch with staff";
    if (!(o.supervisorShare >= 0 && o.supervisorShare <= 0.5)) return "needs a supervisor share between 0 and 0.5";
    if (o.academyDays < 1 || o.academyDays > 720 || o.probationDays < 1 || o.probationDays > 1080)
        return "has an academy or probation of unusable length";
    if (o.retirementAge < 50 || o.retirementAge > 80) return "needs a retirement age between 50 and 80";
    const size_t posts = 1 + o.deputies.size() + o.divisions.size() + o.districts.size();
    if (posts * 2 > static_cast<size_t>(a.strength) + 3) return "has more leaders than it has people to lead";
    return {};
}
} // namespace

std::string validate(const Scenario& s) {
    if (s.districts.empty()) return "a scenario needs at least one district";
    if (s.agencies.empty()) return "a scenario needs at least one agency";
    if (s.civilians < 0 || s.civilians > 1000000) return "civilians must be between 0 and 1000000";
    if (s.incidentTypes.empty()) return "the incident catalogue is empty";
    if (s.contractors.empty()) return "a scenario needs at least one contractor";
    if (!(s.tuning.blockMetres >= 40)) return "tuning.block_metres must be at least 40";
    for (const auto& d : s.districts) {
        if (!s.map.empty()) { // an imported map says where districts are
            if (indexOfName(kDistrictKindNames, d.kind) < 0) return "district '" + d.key + "' has unknown kind '" + d.kind + "'";
            if (std::count_if(s.districts.begin(), s.districts.end(), [&](const DistrictDef& o) { return o.key == d.key; }) != 1)
                return "district '" + d.key + "' repeats a key";
            continue;
        }
        if (indexOfName(kDistrictKindNames, d.kind) < 0) return "district '" + d.key + "' has unknown kind '" + d.kind + "'";
        if (d.blocksX < 1 || d.blocksY < 1 || d.blocksX > 60 || d.blocksY > 60) return "district '" + d.key + "' has a bad size";
        int same = 0;
        for (const auto& o : s.districts) same += o.key == d.key || (o.column == d.column && o.row == d.row);
        if (same != 1) return "district '" + d.key + "' repeats a key or grid position";
    }
    for (const auto& l : s.links) {
        if (!hasKey(s.districts, l.from) || !hasKey(s.districts, l.to))
            return "link " + l.from + "-" + l.to + " names an unknown district";
        if (indexOfName(kRoadKindNames, l.kind) < 0) return "link " + l.from + "-" + l.to + " has unknown kind '" + l.kind + "'";
    }
    for (const auto& a : s.agencies) {
        if (a.strength < 3) return "agency '" + a.key + "' needs at least 3 people";
        int same = 0;
        for (const auto& o : s.agencies) same += o.key == a.key;
        if (same != 1) return "agency key '" + a.key + "' is repeated";
        for (const auto& c : a.capabilities)
            if (indexOfName(kCapabilityNames, c) < 0) return "agency '" + a.key + "' has unknown capability '" + c + "'";
        for (const auto& f : a.fleet)
            if (indexOfName(kVehicleKindNames, f.first) < 0)
                return "agency '" + a.key + "' has unknown vehicle '" + f.first + "'";
        for (const auto& p : a.policies)
            if (indexOfName(kPolicyNames, p.first) < 0) return "agency '" + a.key + "' has unknown policy '" + p.first + "'";
        if (!a.chiefPhilosophy.empty() && indexOfName(est::kPhilosophyNames, a.chiefPhilosophy) < 0)
            return "agency '" + a.key + "' has unknown chief philosophy '" + a.chiefPhilosophy + "'";
        for (const auto& p : a.chiefAttributes)
            if (indexOfName(est::kAttributeNames, p.first) < 0)
                return "agency '" + a.key + "' has unknown chief attribute '" + p.first + "'";
        for (const auto& j : a.jurisdiction) {
            for (const auto& i : j.incidents)
                if (!hasKey(s.incidentTypes, i)) return "agency '" + a.key + "' claims unknown incident '" + i + "'";
            for (const auto& k : j.districtKinds)
                if (indexOfName(kDistrictKindNames, k) < 0)
                    return "agency '" + a.key + "' claims unknown district kind '" + k + "'";
            for (const auto& k : j.roadKinds)
                if (indexOfName(kRoadKindNames, k) < 0) return "agency '" + a.key + "' claims unknown road kind '" + k + "'";
        }
        if (std::string problem = validateOrganisation(a, s); !problem.empty()) return "agency '" + a.key + "' " + problem;
        bool housed = false;
        for (const auto& f : s.facilities) housed |= f.agency == a.key;
        if (!housed) return "agency '" + a.key + "' has no facility";
    }
    for (const auto& f : s.facilities) {
        if (indexOfName(kBuildingKindNames, f.kind) < 0) return "facility '" + f.name + "' has unknown kind '" + f.kind + "'";
        if (!hasKey(s.districts, f.district)) return "facility '" + f.name + "' is in an unknown district";
        if (!f.agency.empty() && !hasKey(s.agencies, f.agency)) return "facility '" + f.name + "' belongs to an unknown agency";
    }
    for (const auto& t : s.incidentTypes) {
        for (const auto& n : t.needs)
            if (indexOfName(kCapabilityNames, n.capability) < 0)
                return "incident '" + t.key + "' needs unknown '" + n.capability + "'";
        for (const auto* other : {&t.escalatesTo, &t.mistakenFor})
            if (!other->empty() && !hasKey(s.incidentTypes, *other))
                return "incident '" + t.key + "' refers to unknown '" + *other + "'";
        for (const auto& k : t.districtKinds)
            if (indexOfName(kDistrictKindNames, k) < 0) return "incident '" + t.key + "' names unknown district kind '" + k + "'";
        if (!t.damageTarget.empty() && indexOfName(kTargetKindNames, t.damageTarget) < 0)
            return "incident '" + t.key + "' has unknown damage target '" + t.damageTarget + "'";
        if (indexOfName(kDamageCauseNames, t.damageCause) < 0)
            return "incident '" + t.key + "' has unknown damage cause '" + t.damageCause + "'";
        if (t.severityMin < 0 || t.severityMax > 1 || t.severityMin > t.severityMax)
            return "incident '" + t.key + "' has a bad severity range";
        if (!t.administrative && t.needs.empty()) return "incident '" + t.key + "' needs at least one capability";
    }
    const DamageModelDef& m = s.damageModel;
    for (size_t i = 0; i < m.materials.of.size(); ++i) {
        const physics::MaterialDef& d = m.materials.of[i];
        if (!(d.toughness.threshold >= 0 && d.toughness.capacity > 0 && d.shed >= 0 && d.shed <= 50 && d.flammability >= 0 &&
              d.flammability <= 1 && d.labour > 0 && d.tonnes >= 0))
            return std::string("damage_model.materials.") + physics::kMaterialNames[i] + " has a value out of range";
    }
    for (const auto& f : m.facades.of)
        if (indexOfName(physics::kMaterialNames, f) < 0) return "damage_model.facades names unknown material '" + f + "'";
    const auto share = [](double v) { return v >= 0 && v <= 1; };
    if (!share(m.roadClosure) || !share(m.structureClosure) || !share(m.cordon) || !(m.laneLoss >= 0 && m.laneLoss <= 0.9) ||
        !(m.clearanceShare >= 0 && m.clearanceShare <= 0.9))
        return "damage_model has a share out of range";
    if (!(m.reach >= 0 && m.reach <= 50) || !(m.standDownDays >= 1) || !(m.burnHours > 0) || !(m.smoulderHours > 0) ||
        m.debrisPerSite < 0 || m.debrisPerSite > 500)
        return "damage_model has a value out of range";
    for (const auto& x : s.equipment) {
        const int c = static_cast<int>(x.category);
        if (x.key.empty() || x.name.empty()) return "an equipment model needs a key and a name";
        if (c < 0 || c >= est::kCategories) return "equipment '" + x.key + "' has an unknown category";
        if (!(x.cost > 0) || !(x.upkeep >= 0) || !(x.durability >= 0.5))
            return "equipment '" + x.key + "' has a bad cost or durability";
        if (!(x.quality >= 0 && x.quality <= 1) || !(x.training >= 0 && x.training <= 1))
            return "equipment '" + x.key + "' has a rating outside 0..1";
    }
    for (const auto& act : s.legislation)
        for (const auto& k : act.sections) {
            const std::string where = "section '" + k.id + "' ";
            if (std::none_of(std::begin(kLawRules), std::end(kLawRules), [&](const char* r) { return k.rule == r; }))
                return where + "has unknown rule '" + k.rule + "'";
            if (act.version < 1 || !(k.value >= 0)) return where + "has a bad version or value";
            for (const auto& matter : k.matters)
                if (k.rule == "federal_offence" ? indexOfName(kOffenceNames, matter) < 0 : !hasKey(s.incidentTypes, matter))
                    return where + "names unknown matter '" + matter + "'";
            for (const auto& t : k.tiers)
                if (indexOfName(kAgencyTierNames, t) < 0) return where + "names unknown tier '" + t + "'";
            for (const auto& a : k.agencies)
                if (!hasKey(s.agencies, a)) return where + "names unknown agency '" + a + "'";
        }
    for (const auto& u : s.suppliers)
        if (!(u.price > 0) || !(u.leadDays >= 1) || !(u.reliability >= 0 && u.reliability <= 1))
            return "supplier '" + u.name + "' has a bad price, lead time or reliability";
    return {};
}

std::string loadScenario(const std::string& scenarioText, const std::string& incidentCatalogueText, Scenario& out) {
    Json root, catalogue;
    std::string error;
    if (!parseJson(scenarioText, root, error)) return "scenario: " + error;
    if (!parseJson(incidentCatalogueText, catalogue, error)) return "incident catalogue: " + error;
    out = Scenario{};
    JsonReader types(catalogue);
    types("incident_types", out.incidentTypes);
    JsonReader reader(root);
    reader.read(root, out);
    if (out.regional()) {
        std::vector<IncidentTypeDef> regional;
        types("regional_incident_types", regional);
        out.incidentTypes.insert(out.incidentTypes.end(), regional.begin(), regional.end());
    }
    if (out.society) {
        std::vector<IncidentTypeDef> more;
        types("society_incident_types", more);
        out.incidentTypes.insert(out.incidentTypes.end(), more.begin(), more.end());
    }
    if (!types.ok()) return "incident catalogue: " + types.error;
    if (!reader.ok()) return "scenario: " + reader.error;
    return validate(out);
}

std::string attachMap(const std::string& mapText, Scenario& s) {
    Json root;
    std::string error;
    if (!parseJson(mapText, root, error)) return "map: " + error;
    auto map = std::make_shared<CityMap>();
    JsonReader reader(root);
    reader.read(root, *map);
    if (!reader.ok()) return "map: " + reader.error;
    if (map->key != s.map) return "map: this is '" + map->key + "', but the scenario needs '" + s.map + "'";
    if (map->junctions.empty() || map->roads.empty() || map->buildings.empty()) return "map: it has no roads or buildings";
    const auto number = [](double v) { return std::isfinite(v) && std::abs(v) < 1e6; };
    const int junctions = sizeOf(map->junctions), roads = sizeOf(map->roads);
    for (const auto& j : map->junctions) {
        if (!number(j.x) || !number(j.y) || !number(j.z)) return "map: a junction has no position";
        if (!hasKey(s.districts, j.district)) return "map: a junction lies in unknown district '" + j.district + "'";
        if (j.control != "open" && j.control != "stop" && j.control != "signals")
            return "map: unknown control '" + j.control + "'";
    }
    for (const auto& r : map->roads) {
        if (r.a < 0 || r.b < 0 || r.a >= junctions || r.b >= junctions || r.a == r.b) return "map: a road has no two ends";
        if (r.course.size() < 2 * kCourseColumns || r.course.size() % kCourseColumns) return "map: a road has no course";
        if (!std::all_of(r.course.begin(), r.course.end(), number)) return "map: a road has a bad course";
        for (size_t i = kCourseColumns; i < r.course.size(); i += kCourseColumns)
            if (std::hypot(r.course[i] - r.course[i - kCourseColumns], r.course[i + 1] - r.course[i - kCourseColumns + 1]) < 1e-3)
                return "map: a road has two points in one place";
        const int kind = indexOfName(kRoadKindNames, r.kind);
        if (kind < 0 || r.kind == "water") return "map: unknown road kind '" + r.kind + "'";
        if (r.lanes[0] < 1 || r.lanes[1] < 0 || !(r.speed > 1 && r.speed < 60)) return "map: a road has no lanes or speed";
        if (!hasKey(s.districts, r.district)) return "map: a road lies in unknown district '" + r.district + "'";
    }
    for (const auto& b : map->buildings) {
        if (indexOfName(kBuildingKindNames, b.kind) < 0) return "map: unknown building kind '" + b.kind + "'";
        if (b.road < 0 || b.road >= roads || b.floors < 1 || !(b.width > 0) || !(b.depth > 0) || !number(b.x) || !number(b.y) ||
            !number(b.doorX) || !number(b.doorY))
            return "map: a building has no size, place or road";
        if (!hasKey(s.districts, b.district)) return "map: a building lies in unknown district '" + b.district + "'";
    }
    for (const auto& l : map->spaces)
        if (l.edge < 0 || l.edge >= roads || !number(l.x) || !number(l.y) || (l.side != 1 && l.side != -1))
            return "map: a parking space has no place";
    for (const auto& f : s.facilities)
        if (std::none_of(map->buildings.begin(), map->buildings.end(), [&](const auto& b) { return b.facility == f.name; }))
            return "map: no building for '" + f.name + "'";
    s.layout = std::move(map);
    return {};
}

} // namespace metro
