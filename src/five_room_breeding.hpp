#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "auto_cattery/breeding/domain.hpp"
#include "auto_cattery/room_planning/domain.hpp"
#include "auto_cattery/room_planning/validator.hpp"
#include "auto_cattery/protection/policy.hpp"
#include "five_room_layout.h"

namespace autocattery::room_planning::five_rooms {

using snapshot::CatId;
using snapshot::CatSnapshot;
using Pair = breeding::BreedingPairScore;
using Cats = std::unordered_map<CatId, const CatSnapshot*>;
using Pedigree = std::unordered_map<CatId, const snapshot::PedigreeEntry*>;
using Coefficients = std::map<std::pair<CatId, CatId>, double>;

/** 统计可遗传基础属性中的 7，装备和突变加成不计入。 */
inline int CountSevens(const CatSnapshot& cat) {
    return static_cast<int>(std::ranges::count(cat.genetic_stats.values, 7));
}

/** 仅使用明确记录无父母且自身 COI 为零的始祖。 */
inline bool IsFounder(const Pedigree& pedigree, CatId id) {
    const auto entry = pedigree.find(id);
    return entry != pedigree.end() && !entry->second->parent_a_id &&
        !entry->second->parent_b_id && entry->second->inbreeding_coefficient == 0.0;
}

/** 预筛房产出的独立野猫后代也可作为外来种源。 */
inline bool IsStrayLine(const Pedigree& pedigree, CatId id) {
    const auto entry = pedigree.find(id);
    return IsFounder(pedigree, id) || (entry != pedigree.end() &&
        entry->second->inbreeding_coefficient == 0.0 && entry->second->parent_a_id &&
        entry->second->parent_b_id && IsFounder(pedigree, *entry->second->parent_a_id) &&
        IsFounder(pedigree, *entry->second->parent_b_id));
}

/** 避免用直接的亲子回交充当核心生产或正常洗血。 */
inline bool ParentOf(const Pedigree& pedigree, CatId parent, CatId child) {
    const auto entry = pedigree.find(child);
    return entry != pedigree.end() && (entry->second->parent_a_id == parent ||
        entry->second->parent_b_id == parent);
}

/** 在任意阶段都排除未知、无效或无缓存的配对 COI。 */
inline std::optional<double> KnownCoi(const Pair& pair) {
    const auto coi = pair.offspring_inbreeding_coefficient;
    return coi && std::isfinite(*coi) && *coi >= 0.0 ? coi : std::nullopt;
}

/** 每间繁育房一晚最多两只种猫，普通住猫单独分配。 @author chenwenjia */
struct BreedingAssignments {
    const Pair* core{};
    const Pair* wash{};
    const Pair* prescreen{};
    bool stable_core{};
    int wash_step{};
    int wash_round{};
    bool backcross{};
};

/** 当前能容纳一对猫的房间。 @author chenwenjia */
struct BreedingRooms {
    bool core{}, wash{}, prescreen{};
};

/** 不同房间不得占用同一只猫。 */
inline bool SharesCat(const Pair& left, const Pair* right) {
    return right && (left.cat_a_id == right->cat_a_id ||
        left.cat_a_id == right->cat_b_id || left.cat_b_id == right->cat_a_id ||
        left.cat_b_id == right->cat_b_id);
}

/** 候选猫与历史亲本分开。固定、受保护的猫可用于核对族谱，但不能被调动。 */
struct BreedingHistory {
    const Cats& known;
    const Pedigree& pedigree;
    const Coefficients& coefficients;

    // 返回第一步的全七亲本。只有原配对与下一步的 COI 都可信时才能认定。
    std::optional<CatId> WashSource(CatId half, CatId partner, double next) const {
        const auto row = pedigree.find(half);
        if (row == pedigree.end() || !row->second->parent_a_id || !row->second->parent_b_id ||
            row->second->inbreeding_coefficient != 0.0 || !known.contains(partner) ||
            CountSevens(*known.at(partner)) != 7 || half == partner ||
            ParentOf(pedigree, partner, half) || ParentOf(pedigree, half, partner) ||
            !std::isfinite(next) || next < 0 || next > CATMOD_TRANSITION_COI) return {};
        const auto a = *row->second->parent_a_id;
        const auto b = *row->second->parent_b_id;
        for (const auto& [stray, source] : {std::pair{a, b}, std::pair{b, a}}) {
            if (stray == source || !IsStrayLine(pedigree, stray) || !known.contains(source) ||
                CountSevens(*known.at(source)) != 7) continue;
            const auto old = coefficients.find(std::minmax(source, partner));
            if (old != coefficients.end() && std::isfinite(old->second) && old->second <= 1.0 &&
                old->second > next && next <= old->second / 2.0 + 1e-8) return source;
        }
        return {};
    }

    // 用已出生的全七后代确认一轮成功，不把预览、搬猫或重复点击算成进度。
    std::optional<CatId> CompletedSource(CatId id) const {
        const auto child = pedigree.find(id);
        if (!known.contains(id) || CountSevens(*known.at(id)) != 7 || child == pedigree.end() ||
            !child->second->parent_a_id || !child->second->parent_b_id ||
            !child->second->inbreeding_coefficient) return {};
        const auto a = *child->second->parent_a_id;
        const auto b = *child->second->parent_b_id;
        const double coi = *child->second->inbreeding_coefficient;
        if (const auto source = WashSource(a, b, coi)) return source;
        return WashSource(b, a, coi);
    }
};

inline bool SeniorSoon(const CatSnapshot& cat) {
    return cat.age_days && *cat.age_days >= CATMOD_SUCCESSION_AGE;
}

inline bool Urgent(const CatSnapshot& cat) {
    const auto cha = cat.genetic_stats.values[static_cast<std::size_t>(snapshot::Stat::Charisma)];
    return SeniorSoon(cat) || cha == 5;
}

enum class Backcross { None, Seed, Rescue };

// 只允许能增加重叠的种子回交，或已核实洗血组合的紧急 7+5 → 7+6 升级。
inline Backcross BackcrossKind(const BreedingHistory& history, const CatSnapshot& parent,
                               const CatSnapshot& child) {
    const auto& row = *history.pedigree.at(child.id);
    if (!row.parent_a_id || !row.parent_b_id || !row.inbreeding_coefficient) return Backcross::None;
    const auto other_id = *row.parent_a_id == parent.id ? *row.parent_b_id : *row.parent_a_id;
    if (other_id == parent.id || !history.known.contains(other_id)) return Backcross::None;
    const auto& other = *history.known.at(other_id);
    if (CountSevens(parent) == 7) {
        if (CountSevens(child) == 6 && CountSevens(other) == 5 &&
            (Urgent(parent) || Urgent(other)) &&
            history.WashSource(other.id, parent.id, *row.inbreeding_coefficient)) {
            return Backcross::Rescue;
        }
        return Backcross::None;
    }
    int gained = 0;
    bool adds_stat = false;
    for (std::size_t i = 0; i < snapshot::kStatCount; ++i) {
        const auto a = parent.genetic_stats.values[i];
        const auto b = other.genetic_stats.values[i];
        const auto c = child.genetic_stats.values[i];
        if (!a || !b || !c) return Backcross::None;
        if (*a == 7) gained += (*c == 7) - (*b == 7);
        if (*a != 7 && *c == 7) adds_stat = true;
    }
    return gained > 0 && adds_stat ? Backcross::Seed : Backcross::None;
}

inline auto SeedKey(const Pair& pair, const Cats& cats) {
    const auto& a = *cats.at(pair.cat_a_id);
    const auto& b = *cats.at(pair.cat_b_id);
    return std::tuple{pair.covered_seven_stats, pair.jointly_stable_seven_stats,
        std::abs(CountSevens(a) - CountSevens(b)), -*KnownCoi(pair), pair.trait_score,
        pair.score, -std::min(a.id, b.id), -std::max(a.id, b.id)};
}

/** 按当前快照重建培养进度，不在存档之外保留跨档状态。 */
inline BreedingAssignments SelectBreeders(
    std::span<const Pair> pairs, const Cats& cats, const Pedigree& pedigree,
    const Coefficients& coefficients, BreedingRooms rooms, const Cats* all_cats = nullptr) {
    BreedingAssignments result;
    const BreedingHistory history{all_cats ? *all_cats : cats, pedigree, coefficients};
    const auto eligible = [&](const Pair& p) {
        const auto coi = KnownCoi(p);
        return p.eligible && p.cat_a_id != p.cat_b_id && cats.contains(p.cat_a_id) &&
            cats.contains(p.cat_b_id) && coi && *coi <= CATMOD_TRANSITION_COI;
    };
    const auto related = [&](const Pair& p) {
        return ParentOf(pedigree, p.cat_a_id, p.cat_b_id) ||
               ParentOf(pedigree, p.cat_b_id, p.cat_a_id);
    };
    // 高龄时让年轻合格组合接班。无替代者时保留健康且仍可繁殖的原配。
    const auto core_key = [&](const Pair& p) {
        const auto& a = *cats.at(p.cat_a_id);
        const auto& b = *cats.at(p.cat_b_id);
        const bool current = a.room_id == CATMOD_CORE_ROOM && b.room_id == CATMOD_CORE_ROOM;
        return std::tuple{-int(SeniorSoon(a)) - int(SeniorSoon(b)), -*KnownCoi(p), current,
            p.trait_score, p.score, -std::min(a.id, b.id), -std::max(a.id, b.id)};
    };
    if (rooms.core) {
        for (const auto& p : pairs) {
            if (!eligible(p) || *KnownCoi(p) > CATMOD_STABLE_COI || related(p) ||
                CountSevens(*cats.at(p.cat_a_id)) != 7 || CountSevens(*cats.at(p.cat_b_id)) != 7) continue;
            if (!result.core || core_key(p) > core_key(*result.core)) result.core = &p;
        }
    }
    result.stable_core = result.core != nullptr;

    // 已经产出全七的半血组合让位给下一轮，避免反复占用 A 房。
    std::set<std::pair<CatId, CatId>> completed;
    std::unordered_set<CatId> round_two, finished_sources;
    for (const auto& [id, cat] : history.known) {
        if (cat->life_stage == snapshot::LifeStage::Dead) continue;
        const auto source = history.CompletedSource(id);
        if (!source) continue;
        const auto& row = *pedigree.at(id);
        const auto a = *row.parent_a_id;
        const auto b = *row.parent_b_id;
        completed.emplace(std::minmax(a, b));
        // 同一条路线已经完成，不再重复第一步。其他野猫和种猫组合仍可培养继任者。
        const auto half = history.WashSource(a, b, *row.inbreeding_coefficient) ? a : b;
        const auto& parents = *pedigree.at(half);
        completed.emplace(std::minmax(*parents.parent_a_id, *parents.parent_b_id));
        finished_sources.insert(*source);
        if (*row.inbreeding_coefficient > CATMOD_WASH_TARGET && !history.CompletedSource(*source))
            round_two.insert(id);
    }
    for (const auto id : finished_sources) round_two.erase(id);
    using WashKey = std::tuple<int, int, double, double, double, CatId, CatId>;
    WashKey wash_key{};
    const auto consider = [&](const Pair& p, int round, int step, bool rescue) {
        const auto& a = *cats.at(p.cat_a_id);
        const auto& b = *cats.at(p.cat_b_id);
        const int priority = round * 3 + (rescue ? 3 : step);
        const WashKey key{priority, std::min(CountSevens(a), CountSevens(b)),
            -*KnownCoi(p), p.trait_score, p.score, -std::min(a.id, b.id), -std::max(a.id, b.id)};
        if (result.wash && key <= wash_key) return;
        wash_key = key;
        result.wash = &p;
        result.wash_step = step;
        result.wash_round = round;
        result.backcross = rescue;
    };
    if (rooms.wash) {
        for (const auto& p : pairs) {
            if (!eligible(p) || SharesCat(p, result.core) ||
                completed.contains(std::minmax(p.cat_a_id, p.cat_b_id))) continue;
            const auto& a = *cats.at(p.cat_a_id);
            const auto& b = *cats.at(p.cat_b_id);
            if (CountSevens(a) == 7 && CountSevens(b) == 7) continue;
            if (related(p)) {
                const bool a_parent = ParentOf(pedigree, a.id, b.id);
                const auto& parent = a_parent ? a : b;
                const auto& child = a_parent ? b : a;
                if (BackcrossKind(history, parent, child) == Backcross::Rescue) {
                    const auto& row = *pedigree.at(child.id);
                    const auto half = *row.parent_a_id == parent.id ? *row.parent_b_id : *row.parent_a_id;
                    const auto source = history.WashSource(half, parent.id, *row.inbreeding_coefficient);
                    if (source && !completed.contains(std::minmax(half, parent.id)))
                        consider(p, round_two.contains(*source) ? 2 : 1, 2, true);
                }
                continue;
            }
            const double next = *KnownCoi(p);
            for (const auto& [half, partner] : {std::pair{a.id, b.id}, std::pair{b.id, a.id}}) {
                if (const auto source = history.WashSource(half, partner, next)) {
                    consider(p, round_two.contains(*source) ? 2 : 1, 2, false);
                } else if (next == 0.0 && CountSevens(*cats.at(partner)) == 7 &&
                           IsStrayLine(pedigree, half)) {
                    consider(p, round_two.contains(partner) ? 2 : 1, 1, false);
                }
            }
        }
    }

    if (!result.stable_core) {
        // 两房联合选种。按可配对数判断避开 B 的两只猫后 A 是否还有选择。
        std::vector<const Pair*> seed_a, seed_b;
        std::unordered_map<CatId, int> degree;
        for (const auto& p : pairs) {
            if (!eligible(p) || SharesCat(p, result.wash) || !p.covered_seven_stats ||
                completed.contains(std::minmax(p.cat_a_id, p.cat_b_id))) continue;
            const auto& a = *cats.at(p.cat_a_id);
            const auto& b = *cats.at(p.cat_b_id);
            if (CountSevens(a) == 7 && CountSevens(b) == 7) continue;
            if (related(p)) {
                if (!rooms.wash || result.wash) continue;
                const bool direct = ParentOf(pedigree, a.id, b.id);
                if (BackcrossKind(history, direct ? a : b, direct ? b : a) != Backcross::Seed) continue;
            } else if (rooms.core && *KnownCoi(p) <= CATMOD_STABLE_COI) {
                seed_b.push_back(&p);
            }
            if (rooms.wash && !result.wash) {
                seed_a.push_back(&p);
                ++degree[a.id];
                ++degree[b.id];
            }
        }
        const auto key_b = [&](const Pair& p) {
            // 上游为每个无序猫对仅生成一条记录，B 本身若在 A 中会被扣两次。
            const bool parallel = !seed_a.empty() &&
                static_cast<int>(seed_a.size()) + 1 > degree[p.cat_a_id] + degree[p.cat_b_id];
            return std::tuple{p.covered_seven_stats == 7, parallel, SeedKey(p, cats)};
        };
        for (const auto* p : seed_b) {
            if (!result.core || key_b(*p) > key_b(*result.core)) result.core = p;
        }
        for (const auto* p : seed_a) {
            if (SharesCat(*p, result.core)) continue;
            if (!result.wash || SeedKey(*p, cats) > SeedKey(*result.wash, cats)) result.wash = p;
        }
        if (result.wash && !result.wash_step) result.backcross = related(*result.wash);
    }
    if (rooms.prescreen) {
        for (const auto& p : pairs) {
            if (!eligible(p) || KnownCoi(p) != 0.0 || SharesCat(p, result.core) ||
                SharesCat(p, result.wash) || !IsFounder(pedigree, p.cat_a_id) ||
                !IsFounder(pedigree, p.cat_b_id)) continue;
            if (!result.prescreen || SeedKey(p, cats) > SeedKey(*result.prescreen, cats))
                result.prescreen = &p;
        }
    }
    return result;
}

/** 保留原生移动适配器的保护、房间能力和真实容量约束。 */
inline RoomPlan PlanFiveRooms(const RoomPlanningInput& input, std::span<const Pair> pairs) {
    RoomPlan plan;
    plan.source_snapshot_id = input.snapshot.snapshot_id;
    plan.algorithm_version = "catmod-five-room-v2";
    const auto validation = ValidateInput(input);
    plan.validation_errors = validation.errors;
    plan.limitations = validation.limitations;
    if (!validation.Valid()) return plan;
    if (input.preview_protection_digest != input.current_protection_digest) {
        plan.disposition = PlanDisposition::CancelAndRepreview;
        return plan;
    }

    const std::array<std::string, 5> ids{CATMOD_WASH_ROOM, CATMOD_CORE_ROOM,
        CATMOD_COMBAT_ROOM, CATMOD_STRAY_ROOM, CATMOD_MUTATION_ROOM};
    std::map<std::string, const snapshot::RoomAttributes*> attributes;
    std::map<std::string, std::size_t> capacity;
    double appeal{};
    for (const auto& id : ids) {
        const auto room = std::ranges::find(input.snapshot.rooms, id, &snapshot::RoomSnapshot::id);
        const auto cap = std::ranges::find(input.room_capabilities, id, &RoomCapability::room_id);
        if (room == input.snapshot.rooms.end() || !room->attributes || cap == input.room_capabilities.end() ||
            cap->can_receive_residents != CapabilityState::Yes || cap->can_release_residents != CapabilityState::Yes ||
            cap->native_capacity_gate != CapabilityState::Yes || cap->player_locked != CapabilityState::No ||
            cap->special_room != CapabilityState::No || cap->forced_residents_present != CapabilityState::No ||
            !std::isfinite(room->attributes->breed_suppression)) {
            plan.validation_errors.push_back("五房尚未解锁或房间状态未知：" + id);
            return plan;
        }
        attributes[id] = &*room->attributes;
        capacity[id] = cap->confirmed_hard_capacity.value_or(input.snapshot.cats.size());
        appeal += room->attributes->appeal;
    }
    bool single_cat_room{};
    for (const auto* id : {CATMOD_COMBAT_ROOM, CATMOD_MUTATION_ROOM}) {
        if (attributes.at(id)->breed_suppression <= CATMOD_BREED_SUPPRESSION) {
            capacity.at(id) = std::min<std::size_t>(1, capacity.at(id));
            single_cat_room = true;
            plan.warnings.push_back("缺少禁止繁殖效果，只安排一只猫：" + std::string(id));
        }
    }
    for (const auto& [room, target] : {std::pair{CATMOD_CORE_ROOM, CATMOD_CORE_STIMULATION},
                                    std::pair{CATMOD_WASH_ROOM, CATMOD_WASH_STIMULATION}}) {
        if (attributes.at(room)->stimulation < target)
            plan.warnings.push_back("刺激未达家具目标，按当前刺激规划：" + std::string(room));
        if (attributes.at(room)->health <= 0)
            plan.warnings.push_back("种猫房健康度不为正：" + std::string(room));
    }
    if (!input.snapshot.capabilities.read_relationships) {
        plan.validation_errors.push_back("族谱数据暂不可用，无法选择繁殖猫");
        return plan;
    }

    Cats breeders, known;
    Pedigree pedigree;
    Coefficients coefficients;
    std::unordered_map<CatId, std::string> destinations;
    std::map<std::string, std::size_t> counts;
    std::vector<const CatSnapshot*> movable;
    for (const auto& row : input.snapshot.pedigree) pedigree.emplace(row.cat_id, &row);
    for (const auto& row : input.snapshot.pedigree_pair_coefficients)
        coefficients.emplace(std::minmax(row.cat_a_id, row.cat_b_id), row.coefficient);

    for (const auto& cat : input.snapshot.cats) {
        known.emplace(cat.id, &cat);
        const auto policy = std::ranges::find(input.protections, cat.id, &protection::ProtectionDecision::cat_id);
        const bool can_move = policy->move_allowed && policy->automatically_managed &&
            !policy->fail_closed && !cat.in_adventure_box && cat.life_stage != snapshot::LifeStage::Dead &&
            cat.life_stage != snapshot::LifeStage::Unknown;
        if (!can_move || policy->fixed_room) {
            const auto room = can_move ? *policy->fixed_room : cat.room_id.value_or("Outside");
            destinations.emplace(cat.id, room);
            ++counts[room];
            continue;
        }
        movable.push_back(&cat);
        const auto charisma = cat.genetic_stats.values[static_cast<std::size_t>(snapshot::Stat::Charisma)];
        if (cat.life_stage == snapshot::LifeStage::Adult && cat.injured != snapshot::TriState::Yes &&
            cat.available_for_breeding == snapshot::TriState::Yes && charisma.value_or(0) >= 5)
            breeders.emplace(cat.id, &cat);
    }
    std::ranges::sort(movable, {}, &CatSnapshot::id);
    for (const auto* room : {CATMOD_COMBAT_ROOM, CATMOD_MUTATION_ROOM}) {
        if (counts[room] > capacity.at(room)) {
            plan.validation_errors.push_back(
                attributes.at(room)->breed_suppression <= CATMOD_BREED_SUPPRESSION
                    ? "缺少禁止繁殖效果，房内已有多只固定猫：" + std::string(room)
                    : "固定住猫超过房间容量：" + std::string(room));
            return plan;
        }
    }
    const auto can_pair = [&](const char* room) {
        const auto& stats = *attributes.at(room);
        const bool available = counts[room] == 0 && capacity.at(room) >= CATMOD_PAIR_OCCUPANCY &&
            stats.comfort > CATMOD_PAIR_OCCUPANCY && stats.breed_suppression <= CATMOD_BREED_SUPPRESSION;
        if (!available) {
            plan.warnings.push_back("种猫房有固定住猫、容量不足、禁育或入住后的舒适度不为正：" + std::string(room));
        }
        return available;
    };
    const BreedingRooms available{can_pair(CATMOD_CORE_ROOM), can_pair(CATMOD_WASH_ROOM),
        appeal < CATMOD_SKIP_STRAY_APPEAL && can_pair(CATMOD_STRAY_ROOM)};
    const auto selected = SelectBreeders(pairs, breeders, pedigree, coefficients, available, &known);
    const auto place_pair = [&](const Pair* pair, const char* room) {
        if (!pair) return;
        destinations.emplace(pair->cat_a_id, room);
        destinations.emplace(pair->cat_b_id, room);
        counts[room] = CATMOD_PAIR_OCCUPANCY;
    };
    place_pair(selected.core, CATMOD_CORE_ROOM);
    place_pair(selected.wash, CATMOD_WASH_ROOM);
    place_pair(selected.prescreen, CATMOD_STRAY_ROOM);
    if (selected.wash_round == 2) plan.warnings.push_back("首轮全七后代近交仍偏高，继续第二轮洗血");
    if (selected.backcross) plan.warnings.push_back(selected.wash_step
        ? "洗血房：魅力或年龄触发一次应急回交，后代需重新评估近交"
        : "种子期：回交增加重叠属性");
    if (selected.wash_step == 1) plan.warnings.push_back("洗血房：引入无关的新血种猫");
    if (selected.wash_step == 2 && !selected.backcross) plan.warnings.push_back("洗血房：半血后代与另一侧全七种猫配对");
    if (selected.wash_step == 0 && !selected.stable_core)
        plan.warnings.push_back("种子期：优先用互补基础属性积累全七");

    // 单猫房优先留下原住猫，避免两间单猫房交换住猫。
    const auto is_single_cat_room = [&](const std::string& room) {
        return (room == CATMOD_COMBAT_ROOM || room == CATMOD_MUTATION_ROOM) &&
            attributes.at(room)->breed_suppression <= CATMOD_BREED_SUPPRESSION;
    };
    for (const auto* cat : movable) {
        if (!cat->room_id || !is_single_cat_room(*cat->room_id) || destinations.contains(cat->id)) continue;
        const auto& room = *cat->room_id;
        if (counts[room] >= capacity.at(room)) continue;
        destinations.emplace(cat->id, room);
        ++counts[room];
    }

    // 变异房优先收纳繁育池和战斗推荐池之外的成年猫。
    for (const auto* cat : movable) {
        if (destinations.contains(cat->id) || counts[CATMOD_MUTATION_ROOM] >= CATMOD_PAIR_OCCUPANCY ||
            counts[CATMOD_MUTATION_ROOM] >= capacity.at(CATMOD_MUTATION_ROOM) ||
            attributes.at(CATMOD_MUTATION_ROOM)->mutation <= 0 ||
            attributes.at(CATMOD_MUTATION_ROOM)->comfort <= counts[CATMOD_MUTATION_ROOM] + 1) continue;
        const auto decision = std::ranges::find(input.classification.decisions, cat->id, &classification::CatDecision::cat_id);
        if (cat->life_stage == snapshot::LifeStage::Adult && cat->injured == snapshot::TriState::No &&
            !decision->combat_recommended && !decision->breeding_core && !decision->breeding_reserve &&
            CountSevens(*cat) < 7 && !IsFounder(pedigree, cat->id)) {
            destinations.emplace(cat->id, CATMOD_MUTATION_ROOM);
            ++counts[CATMOD_MUTATION_ROOM];
        }
    }
    for (const auto* cat : movable) {
        if (destinations.contains(cat->id)) continue;
        for (const auto* room : {CATMOD_COMBAT_ROOM, CATMOD_MUTATION_ROOM}) {
            if (counts[room] >= capacity.at(room)) continue;
            destinations.emplace(cat->id, room);
            ++counts[room];
            break;
        }
        if (!destinations.contains(cat->id)) {
            plan.validation_errors.push_back(single_cat_room
                ? "缺少禁止繁殖效果，待战和变异房的安全位置不足"
                : "待战和变异房容量不足；请先腾出空间");
            return plan;
        }
    }
    for (const auto& [id, count] : counts) {
        if (capacity.contains(id) && count > capacity.at(id)) {
            plan.validation_errors.push_back("固定住猫超过房间容量：" + id);
            return plan;
        }
    }
    for (const auto& cat : input.snapshot.cats) {
        const auto& room = destinations.at(cat.id);
        const auto from = cat.room_id.value_or("Outside");
        if (from == room) continue;
        const bool leaves_breeding_room = from == CATMOD_WASH_ROOM || from == CATMOD_CORE_ROOM ||
            from == CATMOD_STRAY_ROOM;
        const int priority = is_single_cat_room(room) ? 0 : (is_single_cat_room(from) || leaves_breeding_room ? 2 : 1);
        plan.moves.push_back({cat.id, from, room, "五房培养分配", priority, true});
    }
    // 先腾出单猫房，再让新住猫进入。
    std::ranges::sort(plan.moves, [](const auto& a, const auto& b) {
        return std::tuple{-a.priority, a.cat_id} < std::tuple{-b.priority, b.cat_id};
    });
    plan.fully_satisfied = true;
    plan.disposition = PlanDisposition::Complete;
    plan.move_execution_allowed = !plan.moves.empty();
    return plan;
}

}  // namespace autocattery::room_planning::five_rooms
