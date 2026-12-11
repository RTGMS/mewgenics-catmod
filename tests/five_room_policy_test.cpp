#include <cassert>
#include <cstring>
#include <vector>

#include "five_room_breeding.hpp"

using namespace autocattery;
using namespace autocattery::room_planning::five_rooms;

/** 测试数据中的非七属性固定为 5，猫 ID 对应族谱。 */
CatSnapshot Cat(CatId id, unsigned sevens) {
    CatSnapshot cat;
    cat.id = id;
    for (unsigned i = 0; i < snapshot::kStatCount; ++i) {
        cat.genetic_stats.values[i] = i < sevens ? 7 : 5;
    }
    return cat;
}

/** 生成已通过原版适配器检查的候选，COI 缺失用 nullopt 表示。 */
Pair Candidate(CatId a, CatId b, int coverage, int shared, std::optional<double> coi) {
    Pair result;
    result.cat_a_id = a;
    result.cat_b_id = b;
    result.eligible = true;
    result.covered_seven_stats = static_cast<std::size_t>(coverage);
    result.jointly_stable_seven_stats = static_cast<std::size_t>(shared);
    result.offspring_inbreeding_coefficient = coi;
    return result;
}

/** 验证刺激不足仍可配种，缺禁育时只填安全位置。 */
void TestRoomPlan() {
    snapshot::HouseSnapshot house;
    house.snapshot_id = 1;
    house.capabilities.read_relationships = true;
    house.cats = {Cat(1, 7), Cat(2, 7), Cat(3, 3), Cat(4, 2)};
    for (auto& cat : house.cats) {
        cat.room_id = CATMOD_COMBAT_ROOM;
        cat.life_stage = snapshot::LifeStage::Adult;
        cat.available_for_breeding = snapshot::TriState::Yes;
        cat.injured = snapshot::TriState::No;
    }
    house.pedigree = {{1, {}, {}, 0.0}, {2, {}, {}, 0.0}, {3, {}, {}, 0.0}};
    house.pedigree_pair_coefficients = {{1, 2, 0.0}, {1, 3, 0.0}};
    classification::ClassificationPlan classification;
    classification.source_snapshot_id = house.snapshot_id;
    std::vector<protection::ProtectionDecision> protections;
    for (const auto& cat : house.cats) {
        protection::ProtectionDecision rule;
        rule.cat_id = cat.id;
        rule.fixed_room = cat.id == 4 ? std::optional<std::string>(CATMOD_COMBAT_ROOM) : std::nullopt;
        rule.move_allowed = cat.id != 4;
        protections.push_back(rule);
        classification::CatDecision decision;
        decision.cat_id = cat.id;
        decision.protection_level = rule.effective_level;
        decision.move_allowed = rule.move_allowed;
        classification.decisions.push_back(decision);
    }
    std::vector<room_planning::RoomCapability> capabilities;
    for (const auto* name : {CATMOD_WASH_ROOM, CATMOD_CORE_ROOM, CATMOD_COMBAT_ROOM,
                            CATMOD_STRAY_ROOM, CATMOD_MUTATION_ROOM}) {
        snapshot::RoomAttributes attributes;
        attributes.comfort = 4;
        attributes.stimulation = 35;
        attributes.health = 1;
        attributes.appeal = 5;
        attributes.breed_suppression = !std::strcmp(name, CATMOD_COMBAT_ROOM) ||
            !std::strcmp(name, CATMOD_MUTATION_ROOM);
        const auto residents = !std::strcmp(name, CATMOD_COMBAT_ROOM)
            ? std::vector<CatId>{1, 2, 3, 4} : std::vector<CatId>{};
        house.rooms.push_back({name, residents, attributes});
        room_planning::RoomCapability cap;
        cap.room_id = name;
        cap.confirmed_role = room_planning::RoomRole::General;
        cap.special_room = cap.player_locked = cap.forced_residents_present = room_planning::CapabilityState::No;
        cap.can_receive_residents = cap.can_release_residents = cap.native_capacity_gate = room_planning::CapabilityState::Yes;
        capabilities.push_back(cap);
    }
    const auto protection_digest = protection::BuildDigest(protections);
    const room_planning::RoomPlanningInput input{
        house, classification, protections, capabilities, protection_digest, protection_digest};
    const std::vector pairs{Candidate(1, 2, 7, 7, 0.0), Candidate(1, 3, 7, 3, 0.0)};
    auto plan = PlanFiveRooms(input, pairs);
    assert(plan.move_execution_allowed && plan.moves.size() == 2);
    assert(std::ranges::all_of(plan.moves, [](const auto& move) { return move.to_room == CATMOD_CORE_ROOM; }));
    house.rooms[0].attributes->stimulation = 8;
    house.rooms[1].attributes->stimulation = 12;
    plan = PlanFiveRooms(input, pairs);
    assert(plan.move_execution_allowed && plan.moves.size() == 2);
    const auto reports_low_stimulation = [](const auto& warning) { return warning.starts_with("刺激未达"); };
    assert(std::ranges::count_if(plan.warnings, reports_low_stimulation) == 2);

    house.rooms[2].attributes->breed_suppression = 0;
    for (double mutation_room_suppression : {1.0, 0.0}) {
        house.rooms[4].attributes->breed_suppression = mutation_room_suppression;
        plan = PlanFiveRooms(input, pairs);
        assert(plan.move_execution_allowed && plan.moves.size() == 3);
        assert(std::ranges::none_of(plan.moves, [](const auto& move) { return move.cat_id == 4; }));
        const auto parked = std::ranges::find(plan.moves, 3, &room_planning::PlannedMove::cat_id);
        assert(parked != plan.moves.end() && parked->to_room == CATMOD_MUTATION_ROOM);
        if (mutation_room_suppression == 0) assert(parked == std::prev(plan.moves.end()));
    }
    house.rooms[1].attributes->comfort = CATMOD_PAIR_OCCUPANCY;
    house.rooms[0].attributes->comfort = CATMOD_PAIR_OCCUPANCY;
    house.rooms[2].attributes->appeal = CATMOD_SKIP_STRAY_APPEAL;
    plan = PlanFiveRooms(input, pairs);
    assert(!plan.move_execution_allowed && plan.moves.empty() && !plan.validation_errors.empty());
    assert(plan.validation_errors.front().find("安全位置不足") != std::string::npos);
}

int main() {
    const std::vector<CatSnapshot> cats_by_id{
        Cat(1, 7), Cat(2, 7), Cat(3, 3), Cat(4, 6), Cat(5, 7),
        Cat(6, 5), Cat(7, 4), Cat(8, 4), Cat(9, 5), Cat(10, 6), Cat(11, 7)};
    const std::vector<snapshot::PedigreeEntry> records{
        {1, {}, {}, 0.0}, {2, 1, 10, 0.0}, {3, {}, {}, 0.0},
        {4, 3, 1, 0.0}, {5, 4, 2, 0.125}, {6, {}, {}, 0.0},
        {7, {}, {}, 0.0}, {8, {}, {}, 0.0}, {9, 6, 7, 0.0},
        {10, {}, {}, 0.0}, {11, 3, 1, 0.0}};
    Cats all;
    Pedigree pedigree;
    for (const auto& cat : cats_by_id) all.emplace(cat.id, &cat);
    for (const auto& entry : records) pedigree.emplace(entry.cat_id, &entry);
    const Coefficients coi{{{1, 2}, 0.25}, {{2, 4}, 0.125}, {{2, 11}, 0.125}};

    // 初次引入低属性野猫，未知亲缘不得压过已确认的种源。
    const std::vector first{Candidate(1, 2, 7, 7, 0.25), Candidate(1, 3, 7, 3, 0.0),
        Candidate(1, 6, 7, 6, std::nullopt), Candidate(6, 7, 6, 3, 0.0)};
    auto selected = SelectBreeders(first, all, pedigree, coi, {true, true, true});
    assert(selected.wash == &first[1] && selected.wash_step == 1);
    assert(!selected.stable_core);

    // 半血与另一侧配对；真实 COI 必须有下降，不能回配原亲本。
    const std::vector second{Candidate(1, 4, 7, 6, 0.25), Candidate(2, 4, 7, 6, 0.125),
        Candidate(3, 4, 7, 3, 0.25), Candidate(1, 3, 7, 3, 0.0)};
    selected = SelectBreeders(second, all, pedigree, coi, {true, true, false});
    assert(selected.wash == &second[1] && selected.wash_step == 2);
    assert(!selected.prescreen);

    // 半血本身达到全七时可以直接进核心房，不被同一个洗血计划抢走。
    const std::vector third{Candidate(2, 11, 7, 7, 0.125)};
    selected = SelectBreeders(third, all, pedigree, coi, {true, true, true});
    assert(selected.core == &third[0] && selected.stable_core && !selected.wash);

    // 猫舍低吸引时让两只未占用始祖预筛；高吸引跳过预筛。
    const std::vector fourth{Candidate(2, 11, 7, 7, 0.125),
        Candidate(5, 9, 7, 5, 0.0), Candidate(6, 7, 6, 4, 0.0)};
    selected = SelectBreeders(fourth, all, pedigree, coi, {true, true, true});
    assert(selected.core == &fourth[0] && selected.wash == &fourth[1]);
    assert(selected.prescreen == &fourth[2]);
    assert(!SelectBreeders(fourth, all, pedigree, coi, {true, true, false}).prescreen);
    const auto blocked = SelectBreeders(fourth, all, pedigree, coi, {true, false, true});
    assert(blocked.core == &fourth[0] && !blocked.wash);
    TestRoomPlan();
}
