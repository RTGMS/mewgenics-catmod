#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <span>
#include <tuple>
#include <unordered_map>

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
};

/** 当前能容纳一对猫的房间。 @author chenwenjia */
struct BreedingRooms {
    bool core{}, wash{}, prescreen{};
};

/** 两个配对不可占用同一只猫，除非洗血第二步接管核心种猫。 */
inline bool SharesCat(const Pair& left, const Pair* right) {
    return right && (left.cat_a_id == right->cat_a_id ||
        left.cat_a_id == right->cat_b_id || left.cat_b_id == right->cat_a_id ||
        left.cat_b_id == right->cat_b_id);
}

/** 判断半血猫与另一只全七的组合是否真的降低原配对 COI。 */
inline bool IsWashFinisher(
    const Pedigree& pedigree, const Coefficients& coefficients,
    const CatSnapshot& half, const CatSnapshot& partner, double next_coi) {
    const auto entry = pedigree.find(half.id);
    if (entry == pedigree.end() || !entry->second->parent_a_id ||
        !entry->second->parent_b_id || CountSevens(partner) != 7 ||
        entry->second->inbreeding_coefficient != 0.0 ||
        ParentOf(pedigree, partner.id, half.id) || ParentOf(pedigree, half.id, partner.id)) {
        return false;
    }
    const auto a = *entry->second->parent_a_id;
    const auto b = *entry->second->parent_b_id;
    for (const auto& [stray, lineage] : {std::pair{a, b}, std::pair{b, a}}) {
        if (!IsStrayLine(pedigree, stray)) continue;
        const auto old = coefficients.find(std::minmax(lineage, partner.id));
        if (old != coefficients.end() && std::isfinite(old->second) && old->second > next_coi &&
            next_coi <= old->second / 2.0 + 1e-8) return true;
    }
    return false;
}

/** 根据当前族谱重建种子期、核心生产和单边洗血，排序不依赖搬猫顺序。 */
inline BreedingAssignments SelectBreeders(
    std::span<const Pair> pairs, const Cats& cats, const Pedigree& pedigree,
    const Coefficients& coefficients, BreedingRooms rooms) {
    BreedingAssignments result;
    using Key = std::tuple<int, int, int, double, double, double, CatId, CatId>;
    Key core_key{}, wash_key{}, seed_key{}, screening_key{};
    const auto adults = [&](const Pair& pair) {
        return pair.eligible && cats.contains(pair.cat_a_id) && cats.contains(pair.cat_b_id) &&
            !ParentOf(pedigree, pair.cat_a_id, pair.cat_b_id) &&
            !ParentOf(pedigree, pair.cat_b_id, pair.cat_a_id);
    };
    for (const auto& pair : pairs) {
        if (!rooms.core) break;
        const auto coi = KnownCoi(pair);
        if (!coi || *coi > CATMOD_STABLE_COI || !adults(pair)) continue;
        const auto& a = *cats.at(pair.cat_a_id);
        const auto& b = *cats.at(pair.cat_b_id);
        if (CountSevens(a) != 7 || CountSevens(b) != 7) continue;
        const Key key{0, 0, 0, -*coi, pair.trait_score, pair.score, -a.id, -b.id};
        if (!result.core || key > core_key) {
            result.core = &pair;
            core_key = key;
        }
    }
    result.stable_core = result.core != nullptr;

    for (const auto& pair : pairs) {
        if (!rooms.wash) break;
        const auto coi = KnownCoi(pair);
        if (!coi || *coi > CATMOD_TRANSITION_COI || !adults(pair)) continue;
        if (result.core && std::minmax(pair.cat_a_id, pair.cat_b_id) ==
            std::minmax(result.core->cat_a_id, result.core->cat_b_id)) continue;
        const auto& a = *cats.at(pair.cat_a_id);
        const auto& b = *cats.at(pair.cat_b_id);
        const int sevens_a = CountSevens(a);
        const int sevens_b = CountSevens(b);
        const bool new_blood = *coi == 0.0 &&
            ((sevens_a == 7 && IsStrayLine(pedigree, b.id)) ||
             (sevens_b == 7 && IsStrayLine(pedigree, a.id)));
        const bool finish = IsWashFinisher(pedigree, coefficients, a, b, *coi) ||
            IsWashFinisher(pedigree, coefficients, b, a, *coi);
        if (!finish && (!new_blood || SharesCat(pair, result.core))) continue;
        const Key key{finish ? 2 : 1, pair.covered_seven_stats == 7,
            std::min(sevens_a, sevens_b), -*coi, pair.trait_score, pair.score, -a.id, -b.id};
        if (!result.wash || key > wash_key) {
            result.wash = &pair;
            result.wash_step = finish ? 2 : 1;
            wash_key = key;
        }
    }
    if (result.wash && SharesCat(*result.wash, result.core)) {
        result.core = nullptr;
        result.stable_core = false;
    }

    if (!result.stable_core) {
        // 无稳定核心配对时，两个房间可同时推进互补属性。
        for (const auto& pair : pairs) {
            if (!rooms.core) break;
            const auto coi = KnownCoi(pair);
            if (!coi || *coi > CATMOD_STABLE_COI || !adults(pair) || SharesCat(pair, result.wash)) continue;
            const Key key{static_cast<int>(pair.covered_seven_stats),
                static_cast<int>(pair.jointly_stable_seven_stats), 0, -*coi,
                pair.trait_score, pair.score, -pair.cat_a_id, -pair.cat_b_id};
            if (!result.core || key > seed_key) {
                seed_key = key;
                result.core = &pair;
            }
        }
        if (rooms.wash && !result.wash) {
            for (const auto& pair : pairs) {
                const auto coi = KnownCoi(pair);
                if (!coi || *coi > CATMOD_TRANSITION_COI || !pair.eligible ||
                    !cats.contains(pair.cat_a_id) || !cats.contains(pair.cat_b_id) ||
                    SharesCat(pair, result.core)) continue;
                const Key key{static_cast<int>(pair.covered_seven_stats),
                    static_cast<int>(pair.jointly_stable_seven_stats), 0, -*coi,
                    pair.trait_score, pair.score, -pair.cat_a_id, -pair.cat_b_id};
                if (!result.wash || key > wash_key) {
                    result.wash = &pair;
                    wash_key = key;
                }
            }
        }
    }
    if (rooms.prescreen) {
        for (const auto& pair : pairs) {
            if (!adults(pair) || KnownCoi(pair) != 0.0 || SharesCat(pair, result.core) ||
                SharesCat(pair, result.wash) || !IsFounder(pedigree, pair.cat_a_id) ||
                !IsFounder(pedigree, pair.cat_b_id)) continue;
            const Key key{static_cast<int>(pair.covered_seven_stats),
                static_cast<int>(pair.jointly_stable_seven_stats), 0,
                0.0, pair.trait_score, pair.score, -pair.cat_a_id, -pair.cat_b_id};
            if (!result.prescreen || key > screening_key) {
                result.prescreen = &pair;
                screening_key = key;
            }
        }
    }
    return result;
}

/** 保留原生移动适配器的保护、房间能力和真实容量约束。 */
inline RoomPlan PlanFiveRooms(const RoomPlanningInput& input, std::span<const Pair> pairs) {
    RoomPlan plan;
    plan.source_snapshot_id = input.snapshot.snapshot_id;
    plan.algorithm_version = "catmod-five-room-v1";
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
            cap->special_room != CapabilityState::No || cap->forced_residents_present != CapabilityState::No) {
            plan.validation_errors.push_back("五房尚未解锁或房间状态未知：" + id);
            return plan;
        }
        attributes[id] = &*room->attributes;
        capacity[id] = cap->confirmed_hard_capacity.value_or(input.snapshot.cats.size());
        appeal += room->attributes->appeal;
    }
    for (const auto* id : {CATMOD_COMBAT_ROOM, CATMOD_MUTATION_ROOM}) {
        if (attributes.at(id)->breed_suppression <= CATMOD_BREED_SUPPRESSION) {
            plan.validation_errors.push_back("请先整理家具；该房缺少禁止繁殖效果：" + std::string(id));
        }
    }
    for (const auto* id : {CATMOD_WASH_ROOM, CATMOD_CORE_ROOM, CATMOD_STRAY_ROOM}) {
        if (attributes.at(id)->breed_suppression > CATMOD_BREED_SUPPRESSION ||
            capacity.at(id) < std::min<std::size_t>(2, input.snapshot.cats.size())) {
            plan.validation_errors.push_back("繁殖房被禁育或装不下一对猫：" + std::string(id));
        }
    }
    if (!plan.validation_errors.empty()) return plan;
    if (attributes.at(CATMOD_CORE_ROOM)->stimulation < CATMOD_CORE_STIMULATION ||
        attributes.at(CATMOD_WASH_ROOM)->stimulation < CATMOD_WASH_STIMULATION) {
        plan.warnings.push_back("家具库存暂未达到核心房 32／洗血房 25 刺激目标");
    }
    if (!input.snapshot.capabilities.read_relationships) {
        plan.validation_errors.push_back("族谱数据暂不可用，无法选择繁殖猫");
        return plan;
    }

    Cats breeders;
    Pedigree pedigree;
    Coefficients coefficients;
    std::unordered_map<CatId, std::string> destinations;
    std::map<std::string, std::size_t> counts;
    std::vector<const CatSnapshot*> movable;
    for (const auto& row : input.snapshot.pedigree) pedigree.emplace(row.cat_id, &row);
    for (const auto& row : input.snapshot.pedigree_pair_coefficients)
        coefficients.emplace(std::minmax(row.cat_a_id, row.cat_b_id), row.coefficient);

    for (const auto& cat : input.snapshot.cats) {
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
    if (counts[CATMOD_COMBAT_ROOM] > capacity.at(CATMOD_COMBAT_ROOM)) {
        plan.validation_errors.push_back("待战房固定住猫超过容量");
        return plan;
    }
    const auto can_pair = [&](const char* room) {
        const bool available = counts[room] == 0 && capacity.at(room) >= 2 && attributes.at(room)->comfort > 0;
        if (!available) {
            plan.warnings.push_back("种猫房有固定住猫、容量不足或舒适度不为正：" + std::string(room));
        }
        return available;
    };
    const BreedingRooms available{can_pair(CATMOD_CORE_ROOM), can_pair(CATMOD_WASH_ROOM),
        appeal < CATMOD_SKIP_STRAY_APPEAL && can_pair(CATMOD_STRAY_ROOM)};
    const auto selected = SelectBreeders(pairs, breeders, pedigree, coefficients, available);
    const auto place_pair = [&](const Pair* pair, const char* room) {
        if (!pair) return;
        destinations.emplace(pair->cat_a_id, room);
        destinations.emplace(pair->cat_b_id, room);
        counts[room] = 2;
    };
    place_pair(selected.core, CATMOD_CORE_ROOM);
    place_pair(selected.wash, CATMOD_WASH_ROOM);
    place_pair(selected.prescreen, CATMOD_STRAY_ROOM);
    if (selected.wash_step == 1) plan.warnings.push_back("洗血房：引入无关的新血种猫");
    if (selected.wash_step == 2) plan.warnings.push_back("洗血房：半血后代与另一侧全七种猫配对");
    if (selected.wash_step == 0 && !selected.stable_core)
        plan.warnings.push_back("种子期：优先用互补基础属性积累全七");

    // 变异房优先收纳繁育池和战斗推荐池之外的成年猫。
    for (const auto* cat : movable) {
        if (destinations.contains(cat->id) || counts[CATMOD_MUTATION_ROOM] >= 2 ||
            counts[CATMOD_MUTATION_ROOM] >= capacity.at(CATMOD_MUTATION_ROOM) ||
            attributes.at(CATMOD_MUTATION_ROOM)->mutation <= 0 ||
            attributes.at(CATMOD_MUTATION_ROOM)->comfort <= 0) continue;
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
            plan.validation_errors.push_back("待战和变异房容量不足；请先腾出空间");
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
        const int priority = from == CATMOD_WASH_ROOM || from == CATMOD_CORE_ROOM ||
            from == CATMOD_STRAY_ROOM ? 1 : 0;
        plan.moves.push_back({cat.id, from, room, "五房培养分配", priority, true});
    }
    // 优先搬出繁育房的多余住猫，再补入另一间的种猫。
    std::ranges::sort(plan.moves, [](const auto& a, const auto& b) {
        return std::tuple{-a.priority, a.cat_id} < std::tuple{-b.priority, b.cat_id};
    });
    plan.fully_satisfied = true;
    plan.disposition = PlanDisposition::Complete;
    plan.move_execution_allowed = !plan.moves.empty();
    return plan;
}

}  // namespace autocattery::room_planning::five_rooms
