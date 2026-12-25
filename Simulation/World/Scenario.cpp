// SPDX-License-Identifier: Apache-2.0
#include "World/Simulation.h"

namespace metro {

namespace {
template <class T> bool hasKey(const std::vector<T>& v, const std::string& key) {
    for (const auto& e : v)
        if (e.key == key) return true;
    return false;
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
        if (t.severityMin < 0 || t.severityMax > 1 || t.severityMin > t.severityMax)
            return "incident '" + t.key + "' has a bad severity range";
        if (!t.administrative && t.needs.empty()) return "incident '" + t.key + "' needs at least one capability";
    }
    for (const auto& m : s.equipment) {
        const int c = static_cast<int>(m.category);
        if (m.key.empty() || m.name.empty()) return "an equipment model needs a key and a name";
        if (c < 0 || c >= est::kCategories) return "equipment '" + m.key + "' has an unknown category";
        if (!(m.cost > 0) || !(m.upkeep >= 0) || !(m.durability >= 0.5))
            return "equipment '" + m.key + "' has a bad cost or durability";
        if (!(m.quality >= 0 && m.quality <= 1) || !(m.training >= 0 && m.training <= 1))
            return "equipment '" + m.key + "' has a rating outside 0..1";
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
    if (!types.ok()) return "incident catalogue: " + types.error;
    if (!reader.ok()) return "scenario: " + reader.error;
    return validate(out);
}

} // namespace metro
