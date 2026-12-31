// SPDX-License-Identifier: Apache-2.0
// The equipment registry and its supply chain. Every item is tracked from delivery to disposal. Chiefs and their deputies choose
// what to buy, from whom and when; the Director only sets the agency's budget.
#include "Establishment/Establishment.h"

#include <algorithm>
#include <cmath>

namespace metro::est {

namespace {
constexpr size_t kItemNotes = 8;
constexpr double kDeposit = 0.4; ///< share of an order paid when it is placed
bool usable(const Item& i) { return i.status == ItemStatus::InService || i.status == ItemStatus::Stored; }
void record(Item& i, SimTime now, const std::string& text) {
    i.history.push_back("Day " + std::to_string(now / kDay) + ": " + text);
    if (i.history.size() > kItemNotes) i.history.erase(i.history.begin() + 1); // the first entry tells where it came from
}
int required(double perMember, size_t members) {
    if (members == 0) return 0;
    return perMember >= 1 ? static_cast<int>(members)
                          : std::max(1, static_cast<int>(std::ceil(perMember * static_cast<double>(members))));
}
} // namespace

int Establishment::storage(const Agency& ag) const {
    double sound = 0;
    for (Id f : ag.facilities) sound += at(w.buildings, f).condition > 0.4;
    return static_cast<int>(2.5 * ag.authorisedStrength + 40 * sound);
}

Id Establishment::createItem(int model, const Agency& ag, double condition) {
    Item i;
    i.model = model;
    i.agency = ag.id;
    i.building = ag.facilities[0];
    i.condition = condition;
    i.acquired = i.inspected = w.now;
    record(i, w.now, w.now == 0 ? "in the inventory at the start" : "delivered new");
    e.items.push_back(std::move(i));
    return sizeOf(e.items) - 1;
}

void Establishment::stow(Id item) {
    Item& i = at(e.items, item);
    if (i.person != kNo) {
        auto& held = member(i.person).items;
        held.erase(std::remove(held.begin(), held.end(), item), held.end());
    }
    i.person = kNo;
    if (i.status == ItemStatus::InService) i.status = ItemStatus::Stored;
}

void Establishment::hand(Id item, Id person) {
    Item& i = at(e.items, item);
    i.person = person;
    i.status = ItemStatus::InService;
    i.division = member(person).division;
    member(person).items.push_back(item);
}

/// How well a person is equipped for the work of their division: completeness first, then condition and quality.
double Establishment::kitOf(Id person) {
    const Member& m = member(person);
    if (m.division == kNo) return 0;
    const Division& d = at(e.divisions, m.division);
    const auto needs = loadout(d.kind, at(e.agencies, d.agency).armed, modern());
    double sum = 0, total = 0;
    for (const auto& n : needs) {
        const double weight = n.perMember >= 1 ? 1 : 0.6;
        double have = 0;
        for (Id i : m.items) {
            const Item& x = at(e.items, i);
            const ItemModel& k = at(e.models, x.model);
            if (k.category == n.category && x.status == ItemStatus::InService)
                have = std::max(have, 0.35 + 0.4 * x.condition + 0.35 * k.quality);
        }
        if (have <= 0 && n.perMember < 1) { // shared: a colleague's will do
            for (Id p : d.members)
                for (Id i : member(p).items)
                    if (at(e.models, at(e.items, i).model).category == n.category)
                        have = std::max(have, 0.75 * (0.35 + 0.4 * at(e.items, i).condition +
                                                      0.35 * at(e.models, at(e.items, i).model).quality));
        }
        sum += weight * std::min(1.0, have);
        total += weight;
    }
    return total > 0 ? sum / total : 0;
}

void Establishment::distribute(Agency& ag) {
    // Stock by category, best condition last.
    std::array<std::vector<Id>, kCategories> stock;
    for (Id i = 0; i < sizeOf(e.items); ++i) {
        const Item& x = at(e.items, i);
        if (x.agency == ag.id && x.status == ItemStatus::Stored)
            at(stock, static_cast<Id>(at(e.models, x.model).category)).push_back(i);
    }
    for (auto& v : stock)
        std::stable_sort(v.begin(), v.end(), [&](Id a, Id b) { return at(e.items, a).condition < at(e.items, b).condition; });
    const bool armed = institution(ag).armed;
    for (Id id : divisionsOf(ag.id)) {
        Division& d = at(e.divisions, id);
        const auto needs = loadout(d.kind, armed, modern());
        for (Id p : d.members) { // equipment of an earlier trade goes back to the store
            const auto held = member(p).items;
            for (Id i : held) {
                const Category c = at(e.models, at(e.items, i).model).category;
                if (std::none_of(needs.begin(), needs.end(), [&](const Need& n) { return n.category == c; }))
                    stow(i), at(stock, static_cast<Id>(c)).push_back(i);
            }
        }
        for (const auto& n : needs) {
            auto& shelf = at(stock, static_cast<Id>(n.category));
            int open = required(n.perMember, d.members.size());
            const auto holds = [&](Id p) {
                return std::any_of(member(p).items.begin(), member(p).items.end(),
                                   [&](Id i) { return at(e.models, at(e.items, i).model).category == n.category; });
            };
            for (Id p : d.members) open -= holds(p);
            for (Id p : d.members) {
                if (open <= 0 || shelf.empty()) break;
                if (holds(p) || at(w.people, p).status != PersonStatus::Active) continue;
                // Authorisation: only members trained for the model may carry it, and specialist models stay with selective
                // units.
                for (size_t k = shelf.size(); k-- > 0;) {
                    const ItemModel& m = at(e.models, at(e.items, shelf[k]).model);
                    if (member(p).qualification < 0.85 * m.training /* under supervision */ ||
                        (m.authorisation == 2 && !facts(d.kind).selective && d.kind != DivisionKind::Protection))
                        continue;
                    hand(shelf[k], p);
                    shelf.erase(shelf.begin() + static_cast<std::ptrdiff_t>(k));
                    --open;
                    break;
                }
            }
        }
    }
}

void Establishment::wear(Agency& ag) {
    Institution& i = institution(ag);
    double needed = 0;
    int stored = 0;
    for (const auto& x : e.items) {
        if (x.agency != ag.id || x.status >= ItemStatus::Missing) continue;
        needed += at(e.models, x.model).upkeep / 52;
        stored += x.status == ItemStatus::Stored;
    }
    double& fund = i.funds[static_cast<size_t>(Account::Maintenance)];
    const double care = needed > 0 ? clamp01(fund / needed) : 1;
    fund -= care * needed;
    i.spent[static_cast<size_t>(Account::Maintenance)] += care * needed;
    const double crowding = clamp01(static_cast<double>(stored) / std::max(1, storage(ag)) - 1);
    const double lossRate = 0.00035 * (1.35 - ag.culture) * (1.3 - 0.6 * i.stability);
    std::vector<Id> worst;
    for (Id k = 0; k < sizeOf(e.items); ++k) {
        Item& x = at(e.items, k);
        if (x.agency != ag.id || x.status >= ItemStatus::Missing) continue;
        const ItemModel& m = at(e.models, x.model);
        const bool carried = x.status == ItemStatus::InService;
        const double lost = e.supply.uniform();
        x.condition -= (carried ? 1 : 0.15 + 0.8 * crowding) * (1.55 - 0.95 * care) / (52 * m.durability);
        if (x.status == ItemStatus::Workshop) {
            x.condition = std::min(0.9, x.condition + 0.25);
            x.status = ItemStatus::Stored;
            record(x, w.now, "repaired in the workshop");
        }
        if (carried && lost < lossRate) { // nobody notices until the next inspection
            const Id holder = x.person;
            stow(k);
            x.person = holder;
            x.status = ItemStatus::Missing;
            x.inspected = -1;
            continue;
        }
        if (x.condition <= 0.1) {
            stow(k);
            x.status = ItemStatus::Retired;
            record(x, w.now, "worn out and withdrawn");
        } else if (x.condition < 0.45) {
            worst.push_back(k);
        }
    }
    // Money left after routine care repairs the worst items, which is cheaper than replacing them.
    for (Id k : worst) {
        Item& x = at(e.items, k);
        const double cost = 0.12 * at(e.models, x.model).cost;
        if (fund < cost + 2 * needed) break;
        fund -= cost;
        i.spent[static_cast<size_t>(Account::Maintenance)] += cost;
        stow(k);
        x.status = ItemStatus::Workshop;
    }
}

void Establishment::inspect(Division& d) {
    d.inspected = w.now;
    int looked = 0, missing = 0;
    for (Id k = 0; k < sizeOf(e.items); ++k) {
        Item& x = at(e.items, k);
        if (x.division != d.id) continue;
        if (x.status == ItemStatus::Missing && x.inspected < 0) {
            x.inspected = w.now;
            const ItemModel& m = at(e.models, x.model);
            record(x, w.now, "found missing at an inspection");
            ++missing;
            const Id holder = x.person;
            institution(at(w.agencies, d.agency)).losses += m.cost * x.condition;
            openCase("missing_equipment", d.agency, holder, isWeapon(m.category) ? 0.6 : std::min(0.4, 0.1 + m.cost / 30000),
                     0.65,
                     "One " + m.name + " assigned to " + (holder == kNo ? d.name : at(w.people, holder).name) +
                         " cannot be accounted for.",
                     k);
        } else if (usable(x)) {
            x.inspected = w.now;
            ++looked;
        }
    }
    const std::string who = d.supervisor == kNo ? "The division" : at(w.people, d.supervisor).name;
    note(d,
         who + " inspects " + std::to_string(looked) + " items" + (missing ? "; " + std::to_string(missing) + " missing" : ""));
}

int Establishment::chooseModel(const Agency& ag, Category c, Id buyer, bool specialist) {
    double reference = 0;
    int options = 0;
    for (const auto& m : e.models)
        if (m.category == c) reference += m.cost, ++options;
    if (!options) return -1;
    reference /= options;
    const Profile& p = profile(buyer);
    // The chief sets the direction, the buyer does the sums.
    const Id chief = ag.positions[0].holder;
    const PhilosophyFacts& f = facts(profile(chief == kNo ? buyer : chief).philosophy);
    // Financial skill decides whether the buyer sees the cost over the whole life of the item or only the price on the label.
    const double insight = clamp01(1.6 * p.finance - 0.35);
    const double keen = 0.35 + 0.9 * f.daring + 0.3 * p.operational;
    int best = -1;
    double score = -1e9;
    for (int k = 0; k < sizeOf(e.models); ++k) {
        const ItemModel& m = at(e.models, k);
        if (m.category != c || (m.authorisation == 2 && !specialist)) continue;
        const double yearly = (m.cost / m.durability + m.upkeep) / (reference / 7.0 + reference * 0.08);
        const double seen = lerp(m.cost / reference, yearly, insight);
        const double x = keen * m.quality * 1.6 - (0.35 + 1.1 * f.thrift) * seen + e.supply.normal(0, 0.05);
        if (x > score) score = x, best = k;
    }
    return best;
}

int Establishment::chooseSupplier(Id buyer) {
    const Profile& p = profile(buyer);
    const double integrity = official(buyer).integrity;
    // A buyer of weak integrity has a familiar supplier and pays for the friendship.
    if (integrity < 0.62 && e.supply.chance(1.6 * (0.7 - integrity))) return buyer % sizeOf(e.suppliers);
    const double prudence = 0.35 + 1.3 * p.finance;
    int best = 0;
    double score = -1e9;
    for (int k = 0; k < sizeOf(e.suppliers); ++k) {
        const Supplier& u = at(e.suppliers, k);
        if (!u.solvent) continue;
        const int known = u.delivered + u.late + u.failed;
        const double seen =
            known < 3 ? u.reliability : 0.5 * u.reliability + 0.5 * (static_cast<double>(u.delivered) + 0.5 * u.late) / known;
        const double x =
            -1.6 * u.price + 2.4 * prudence * seen - 0.004 * u.leadDays * (0.5 + p.operational) + e.supply.normal(0, 0.06);
        if (x > score) score = x, best = k;
    }
    return best;
}

void Establishment::maintainStock(Agency& ag, double money) {
    if (e.schema == 0) return;
    Institution& i = institution(ag);
    i.funds[static_cast<size_t>(Account::Equipment)] += 0.5 * money;
    i.funds[static_cast<size_t>(Account::Maintenance)] += 0.5 * money;
    double kit = 0;
    int people = 0;
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status < PersonStatus::Retired && member(p.id).division != kNo) kit += kitOf(p.id), ++people;
    if (people) ag.equipment = kit / people; // the store is what the registry says it is
}

void Establishment::procure(Agency& ag) {
    const Id chief = ag.positions[0].holder;
    if (chief == kNo) return; // nobody may sign
    Institution& i = institution(ag);
    const PhilosophyFacts& f = facts(profile(chief).philosophy);
    const int post = resourcesPost(ag);
    const Id quartermaster = post >= 0 && at(ag.positions, post).holder != kNo ? at(ag.positions, post).holder : chief;
    // A manager with financial skill replaces equipment before it fails; others wait until it is gone.
    const double renewAt = 0.12 + 0.28 * profile(quartermaster).finance * (0.5 + f.thrift * 0.5);
    std::array<int, kCategories> have{}, coming{}, wanted{}, spare{};
    std::array<Id, kCategories> asker{};
    asker.fill(kNo);
    for (const auto& x : e.items) {
        if (x.agency != ag.id || x.status >= ItemStatus::Missing) continue;
        const Id c = static_cast<Id>(at(e.models, x.model).category);
        if (x.condition > renewAt)
            ++at(have, c);
        else
            ++at(spare, c);
    }
    for (const auto& o : e.orders)
        if (o.agency == ag.id && o.status <= OrderStatus::Delayed)
            at(coming, static_cast<Id>(at(e.models, o.model).category)) += o.quantity;
    std::array<bool, kCategories> special{};
    for (Id id : divisionsOf(ag.id)) {
        const Division& d = at(e.divisions, id);
        for (const auto& n : loadout(d.kind, i.armed, modern())) {
            const Id c = static_cast<Id>(n.category);
            const int need = required(n.perMember, static_cast<size_t>(std::max(sizeOf(d.members), facts(d.kind).minimum)));
            at(wanted, c) += need;
            if (facts(d.kind).selective || d.kind == DivisionKind::Protection) at(special, c) = true;
            if (at(asker, c) == kNo || facts(d.kind).selective) at(asker, c) = id;
        }
    }
    int short_ = 0, all = 0;
    std::vector<std::pair<int, int>> queue;
    for (int c = 0; c < kCategories; ++c) {
        all += at(wanted, c);
        short_ += std::max(0, at(wanted, c) - at(have, c) - at(spare, c));
        if (at(wanted, c) > at(have, c) + at(coming, c)) queue.push_back({carry(static_cast<Category>(c)).priority, c});
    }
    i.shortage = all ? static_cast<double>(short_) / all : 0;
    std::sort(queue.begin(), queue.end());

    double& fund = i.funds[static_cast<size_t>(Account::Equipment)];
    int stored = 0;
    for (const auto& x : e.items) stored += x.agency == ag.id && x.status == ItemStatus::Stored;
    int room = std::max(0, storage(ag) - stored);
    int proposals = 0;
    for (const auto& [priority, c] : queue) {
        if (++proposals > 3) break; // the staff can prepare only so many papers a week
        const Id division = at(asker, c);
        Id proposer = at(e.divisions, division).commander;
        if (proposer == kNo) proposer = quartermaster;
        const int model = chooseModel(ag, static_cast<Category>(c), quartermaster, at(special, c));
        if (model < 0) continue;
        const int supplier = chooseSupplier(quartermaster);
        Order o;
        o.agency = ag.id;
        o.division = division;
        o.proposer = proposer;
        o.model = model;
        o.supplier = supplier;
        o.unitPrice = at(e.models, model).cost * at(e.suppliers, supplier).price;
        const int gap = at(wanted, c) - at(have, c) - at(coming, c);
        // Large orders for people who like growth, small ones for careful buyers; never more than fits in the store.
        const double committed = equipmentCommitments(e, ag.id);
        const int affordable = static_cast<int>(std::max(0.0, fund - committed) / o.unitPrice);
        o.quantity = std::min({gap, std::max(1, affordable), std::max(1, room)});
        o.proposed = w.now;
        o.reason = at(have, c) + at(spare, c) < at(wanted, c)
                       ? "missing for " + std::to_string(gap) + (gap == 1 ? " place" : " places")
                       : "replacement of worn items";
        const double cost = o.unitPrice * o.quantity;
        const bool big = cost > income(ag) * 0.03;
        o.approver = big ? chief : quartermaster;
        // For what officers cannot work without, a chief may draw on the general balance.
        const double gapMoney = cost + committed - fund;
        if (gapMoney > 0 && priority <= 4 && ag.balance - gapMoney > 0.25 * income(ag)) {
            ag.balance -= gapMoney;
            fund += gapMoney;
        }
        if (fund - committed + 1e-6 < cost) {
            // Not affordable now: note the refusal once, so that the shortage leaves a trace, and try again when there is money.
            bool noted = false;
            for (size_t k = e.orders.size(); k-- > 0 && w.now - e.orders[k].proposed < 60 * kDay;)
                noted |= e.orders[k].agency == ag.id && e.orders[k].status == OrderStatus::Refused &&
                         at(e.models, e.orders[k].model).category == static_cast<Category>(c);
            if (!noted) {
                o.id = sizeOf(e.orders);
                o.status = OrderStatus::Refused;
                o.closed = w.now;
                o.note = "insufficient uncommitted money in the equipment account";
                e.orders.push_back(std::move(o));
            }
            continue;
        }
        o.id = sizeOf(e.orders);
        o.status = OrderStatus::Ordered;
        o.paid = kDeposit * cost;
        fund -= o.paid;
        i.spent[static_cast<size_t>(Account::Equipment)] += o.paid;
        const double pace = e.supply.range(0.85, 1.25);
        o.due = w.now + static_cast<SimTime>(at(e.suppliers, supplier).leadDays * pace) * kDay;
        room -= o.quantity;
        if (big)
            s.log(LogCategory::Agency, 0,
                  ag.shortName + " orders " + std::to_string(o.quantity) + " x " + at(e.models, model).name + " from " +
                      at(e.suppliers, supplier).name + ".",
                  ag.id);
        e.orders.push_back(std::move(o));
    }
}

void Establishment::ordersDay() {
    for (Id k = 0; k < sizeOf(e.orders); ++k) {
        Order& o = at(e.orders, k);
        if ((o.status != OrderStatus::Ordered && o.status != OrderStatus::Delayed) || w.now < o.due) continue;
        Agency& ag = at(w.agencies, o.agency);
        Institution& i = institution(ag);
        Supplier& u = at(e.suppliers, o.supplier);
        const double luck = e.supply.uniform(), quality = e.supply.uniform();
        const ItemModel& m = at(e.models, o.model);
        if (luck > u.reliability + 0.82 * (1 - u.reliability) || !u.solvent) {
            o.status = OrderStatus::Failed;
            o.closed = w.now;
            o.note = "the supplier could not deliver; the deposit is lost";
            ++u.failed;
            if (u.reliability < 0.85) u.solvent = false; // weak suppliers go under; they are back at the next annual review
            i.losses += o.paid;
            if (o.approver != kNo) {
                s.remember(official(o.approver), "procurement_failed", -0.4, 0.5);
                profile(o.approver).learned[static_cast<size_t>(Plan::FundEquipment)] -= 0.02;
            }
            s.log(LogCategory::Agency, 1,
                  u.name + " fails to deliver " + std::to_string(o.quantity) + " x " + m.name + " to the " + ag.shortName + ".",
                  ag.id);
            continue;
        }
        if (luck > u.reliability && o.delays < 4) {
            o.status = OrderStatus::Delayed;
            ++o.delays;
            if (o.delays == 1) ++u.late;
            o.due = w.now + e.supply.between(14, 50) * kDay;
            o.note = "delayed by the supplier";
            continue;
        }
        const double rest = o.unitPrice * o.quantity - o.paid;
        i.funds[static_cast<size_t>(Account::Equipment)] -= rest; // may overdraw: the bill was agreed
        i.spent[static_cast<size_t>(Account::Equipment)] += rest;
        o.paid += rest;
        o.status = OrderStatus::Delivered;
        o.closed = w.now;
        o.received = o.quantity;
        ++u.delivered;
        const bool poor = quality > 0.55 + 0.45 * u.reliability;
        // Each new item takes the place of the most worn one of its kind.
        std::vector<std::pair<double, Id>> old;
        for (Id x = 0; x < sizeOf(e.items); ++x)
            if (at(e.items, x).agency == ag.id && usable(at(e.items, x)) &&
                at(e.models, at(e.items, x).model).category == m.category && at(e.items, x).condition < 0.4)
                old.push_back({at(e.items, x).condition, x});
        std::sort(old.begin(), old.end());
        // Losses that were written up come first in the replacement record.
        std::vector<char> covered(e.items.size(), 0);
        for (const auto& x : e.items)
            if (x.replaces != kNo) at(covered, x.replaces) = 1;
        std::vector<std::pair<double, Id>> lost;
        for (Id gap = 0; gap < sizeOf(e.items); ++gap) {
            const Item& x = at(e.items, gap);
            if (x.agency == ag.id && x.status == ItemStatus::Missing && x.inspected >= 0 && !at(covered, gap) &&
                at(e.models, x.model).category == m.category)
                lost.push_back({0, gap});
        }
        old.insert(old.begin(), lost.begin(), lost.end());
        for (int n = 0; n < o.quantity; ++n) {
            const Id item = createItem(o.model, ag, poor ? 0.62 : 1.0);
            at(e.items, item).division = o.division;
            if (static_cast<size_t>(n) < old.size()) {
                const Id gone = old[static_cast<size_t>(n)].second;
                at(e.items, item).replaces = gone;
                if (at(e.items, gone).status == ItemStatus::Missing) {
                    record(at(e.items, gone), w.now, "written off and replaced");
                } else {
                    stow(gone);
                    at(e.items, gone).status = ItemStatus::Retired;
                    record(at(e.items, gone), w.now, "replaced and withdrawn");
                }
            }
        }
        if (poor) o.note = "a poor batch: already worn on arrival";
    }
}

} // namespace metro::est
