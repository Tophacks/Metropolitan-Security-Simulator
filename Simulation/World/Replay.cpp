// SPDX-License-Identifier: Apache-2.0
#include "World/Replay.h"

#include "World/JsonView.h"
#include "World/View.h"

#include <algorithm>
#include <array>

namespace metro {

namespace {
constexpr SimTime kAfter = 45; ///< seconds that are still recorded afterwards
constexpr SimTime kGlance = 5; ///< how often it is looked whether something has begun
constexpr EntityBudget kSeen{75, 40, 70};

/// Whether something happened that people will ask about.
bool significant(const Simulation& sim, Id about, SimTime since) {
    return std::any_of(sim.w.society.moments.rbegin(), sim.w.society.moments.rend(), [&](const Moment& m) {
        return m.contact == about && m.t >= since &&
               (m.kind == MomentKind::Attack || m.kind == MomentKind::Force || m.kind == MomentKind::Fall ||
                m.kind == MomentKind::Grapple || m.kind == MomentKind::Meet || m.kind == MomentKind::Show ||
                m.kind == MomentKind::Restrained);
    });
}
/// One more picture. The plan of a building comes with the first one that shows it, afterwards only those who are there.
void picture(const Simulation& sim, Replay& r, Id building) {
    std::string seen = entitiesJson(sim, r.x, r.y, kSeen);
    if (building != kNone) {
        seen.pop_back();
        seen += ",\"inside\":" + interiorJson(sim, building, r.inside != building) + "}";
        r.inside = building;
    }
    r.bytes += seen.size(), r.to = sim.w.now;
    r.frames.push_back(std::move(seen));
}
} // namespace

size_t Recorder::bytes() const {
    size_t n = 0;
    for (const auto& r : all_) n += r.bytes;
    return n;
}

void Recorder::close(const Simulation& sim, Replay& r) {
    r.closed = true;
    if (!significant(sim, r.about, r.from - kGlance)) r.frames.clear(); // it may have begun just before the first look
    if (r.about <= battleKey(0)) {
        r.outcome = at(sim.w.campaign.engagements, battleKey(0) - r.about).battle.outcome;
    } else if (r.about < 0) {
        for (const auto& c : sim.w.society.clashes)
            if (clashKey(c.id) == r.about) r.outcome = c.outcome;
    } else {
        r.outcome = at(sim.w.society.contacts, r.about).outcome;
    }
}

/// One picture of every encounter that is on.
void Recorder::look(const Simulation& sim) {
    const auto& s = sim.w.society;
    struct Now {
        Id about, district;
        double x, y;
        const char* words;
        Id building = kNone;
    };
    std::vector<Now> on;
    if (const Engagement* e = sim.engagementNow(); e && e->fighting)
        on.push_back({battleKey(e->id), e->district, e->x, e->y,
                      e->building != kNone ? "A fight in a building" : "A fight in the street", e->building});
    for (const auto& c : s.clashes)
        if (c.stage == ClashStage::Facing || c.stage == ClashStage::Open)
            on.push_back({clashKey(c.id), c.district, c.x, c.y, "Two groups in the street"});
    for (const auto& k : s.contacts) {
        if (!k.standoff || k.stage == ContactStage::Over || k.stage == ContactStage::Transport) continue;
        double x, y, h;
        sim.bodyPosition(at(sim.w.civilians, k.civilian).body, x, y, h);
        on.push_back({k.id, at(sim.w.incidents, k.incident).district, x, y, "A dangerous encounter", k.building});
    }
    size_t open = 0;
    for (auto& r : all_) {
        if (r.closed) { // whoever is still being driven to a station has no outcome before that
            if (r.outcome.empty() && r.about >= 0) r.outcome = at(s.contacts, r.about).outcome;
            continue;
        }
        ++open;
        Id building = kNone;
        const auto now = std::find_if(on.begin(), on.end(), [&](const Now& n) { return n.about == r.about; });
        if (now == on.end()) {
            if (!r.over) r.over = sim.w.now;
            if (sim.w.now - r.over > kAfter) {
                close(sim, r);
                continue;
            }
        } else {
            r.x = now->x, r.y = now->y, r.over = 0, building = now->building;
            on.erase(now);
        }
        if (r.frames.size() >= kFrames) {
            close(sim, r);
            continue;
        }
        if (!r.frames.empty() && sim.w.now <= r.to) continue;
        picture(sim, r, building);
    }
    // Those in which nothing happened are let go, and the oldest when there are too many.
    std::erase_if(all_, [](const Replay& r) { return r.closed && r.frames.empty(); });
    for (const auto& n : on) {
        if (open >= kAtOnce || std::any_of(all_.begin(), all_.end(), [&](const Replay& r) { return r.about == n.about; }))
            continue;
        Replay r;
        r.id = next_++, r.about = n.about, r.district = n.district, r.from = r.to = sim.w.now;
        r.x = n.x, r.y = n.y, r.words = n.words;
        picture(sim, r, n.building);
        all_.push_back(std::move(r));
        ++open;
    }
    while (all_.size() > kReplays || bytes() > kBytes) {
        const auto old = std::find_if(all_.begin(), all_.end(), [](const Replay& r) { return r.closed; });
        if (old != all_.end())
            all_.erase(old);
        else
            all_.pop_front();
    }
}

void Recorder::advance(Simulation& sim, SimTime seconds) {
    if (!sim.w.society.enabled) return sim.advance(seconds);
    const SimTime fine = seconds > 300 ? 2 : 1; // at high speed every other second is enough
    while (seconds > 0) {
        const bool busy = std::any_of(all_.begin(), all_.end(), [](const Replay& r) { return !r.closed; });
        const SimTime step = std::min(seconds, busy ? fine : kGlance);
        sim.advance(step);
        seconds -= step;
        look(sim);
    }
}

std::string Recorder::listJson() const {
    std::string out = "[";
    for (const auto& r : all_) {
        if (out.size() > 1) out += ',';
        Obj o(out);
        o.integer("id", r.id);
        o.integer("about", r.about);
        o.integer("district", r.district);
        o.integer("from", r.from);
        o.integer("to", r.to);
        o.num("x", r.x, 1), o.num("y", r.y, 1);
        o.flag("closed", r.closed);
        o.integer("frames", static_cast<int64_t>(r.frames.size()));
        o.str("words", r.words), o.str("outcome", r.outcome);
    }
    return out + "]";
}

std::string Recorder::framesJson(Id id, size_t from) const {
    std::string out = "{\"frames\":[";
    size_t n = from;
    for (const auto& r : all_)
        if (r.id == id)
            for (; n < r.frames.size() && n < from + 40; ++n) {
                if (n > from) out += ',';
                out += r.frames[n];
            }
    return out + "],\"next\":" + std::to_string(n) + "}";
}

} // namespace metro
