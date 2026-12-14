#include <cassert>
#include <cstring>
#include <limits>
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
        attributes.comfort = CATMOD_COMFORT_FLOOR;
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
    house.rooms[1].attributes->comfort = CATMOD_COMFORT_FLOOR - 1;
    house.rooms[0].attributes->comfort = CATMOD_COMFORT_FLOOR - 1;
    house.rooms[2].attributes->appeal = CATMOD_SKIP_STRAY_APPEAL;
    plan = PlanFiveRooms(input, pairs);
    assert(!plan.move_execution_allowed && plan.moves.empty() && !plan.validation_errors.empty());
    assert(plan.validation_errors.front().find("安全位置不足") != std::string::npos);
}

void TestBreedingStages() {
    std::vector cats{Cat(1,7), Cat(2,7), Cat(3,3), Cat(4,5), Cat(5,7),
                     Cat(6,4), Cat(7,6), Cat(8,7), Cat(9,6), Cat(10,7)};
    std::vector<snapshot::PedigreeEntry> rows{
        {1, {}, {}, 0.0}, {2, {}, {}, 0.4375}, {3, {}, {}, 0.0}, {4, 1, 3, 0.0},
        {5, 4, 2, 0.2578125}, {6, {}, {}, 0.0}, {7, 5, 6, 0.0},
        {8, {}, {}, 0.4375}, {9, 4, 2, 0.2578125}, {10, 7, 8, 0.193359375}};
    Cats known;
    Pedigree pedigree;
    for (const auto& cat : cats) known.emplace(cat.id, &cat);
    for (const auto& row : rows) pedigree.emplace(row.cat_id, &row);
    const Coefficients coefficients{{{1,2},0.515625}, {{5,8},0.38671875}};
    const BreedingRooms both{true,true,false};
    const BreedingRooms a_only{false,true,false};
    known.erase(5);
    known.erase(10);
    // 亲本固定在其他房间也能核实，但不参与移动。普通亲本和缺失属性不能确认洗血。
    Cats pool{{2,&cats[1]},{4,&cats[3]}};
    const std::vector finish{Candidate(2,4,7,5,0.2578125)};
    auto pick = SelectBreeders(finish, pool, pedigree, coefficients, a_only, &known);
    assert(pick.wash_step == 2 && pick.wash_round == 1);
    cats[0].genetic_stats.values[0] = 5;
    assert(!SelectBreeders(finish,pool,pedigree,coefficients,a_only,&known).wash_step);
    cats[0].genetic_stats.values[0] = 7;
    assert(!SelectBreeders(finish,pool,pedigree,coefficients,a_only).wash_step);
    assert(!SelectBreeders(finish,pool,pedigree,{},a_only,&known).wash_step);

    // 已确认 7+5 的洗血组合，魅力足且年轻时不回交，低魅力或高龄才允许一次升级。
    const std::vector upgrade{finish[0],Candidate(2,9,7,6,0.390625)};
    auto& cha = cats[3].genetic_stats.values[static_cast<std::size_t>(snapshot::Stat::Charisma)];
    cha = 6;
    pick = SelectBreeders(upgrade,known,pedigree,coefficients,both);
    assert(pick.wash == &upgrade[0] && !pick.backcross);
    cha = 5;
    pick = SelectBreeders(upgrade,known,pedigree,coefficients,both);
    assert(pick.wash == &upgrade[1] && pick.backcross);
    cha = 6;
    cats[1].age_days = CATMOD_SUCCESSION_AGE;
    assert(SelectBreeders(upgrade,known,pedigree,coefficients,both).backcross);
    cats[1].age_days.reset();

    // 第一轮全七出生后，复查同一快照不会推进第二轮。新半血长大后再做第二步。
    known.emplace(5,&cats[4]);
    const std::vector again{finish[0],Candidate(5,6,7,4,0.0),Candidate(1,3,7,3,0.0)};
    for (int i=0; i<2; ++i) {
        pick = SelectBreeders(again,known,pedigree,coefficients,both);
        assert(pick.wash == &again[1] && pick.wash_round == 2 && pick.wash_step == 1);
    }
    const std::vector second{again[1], Candidate(7,8,7,6,0.193359375)};
    pick = SelectBreeders(second,known,pedigree,coefficients,both);
    assert(pick.wash == &second[1] && pick.wash_round == 2 && pick.wash_step == 2);
    known.emplace(10,&cats[9]);
    const std::vector after{second[0],second[1],Candidate(10,3,7,3,0.0)};
    pick = SelectBreeders(after,known,pedigree,coefficients,both);
    assert(pick.wash_round != 2 && pick.wash != &after[1]);

    // 全七核心先锁定，另一条洗血线不能借走同一只猫。年龄到阈值才切换。
    const std::vector core{Candidate(1,8,7,7,0.0),Candidate(2,8,7,7,0.125)};
    cats[0].age_days = CATMOD_SUCCESSION_AGE - 1;
    assert(SelectBreeders(core,known,pedigree,coefficients,both).core == &core[0]);
    cats[0].age_days = CATMOD_SUCCESSION_AGE;
    assert(SelectBreeders(core,known,pedigree,coefficients,both).core == &core[1]);
    assert(SelectBreeders(std::span(core).first(1),known,pedigree,coefficients,both).core == &core[0]);
}

void TestSeeds() {
    std::vector cats{Cat(1,1),Cat(2,6),Cat(3,3),Cat(4,4),Cat(5,5)};
    Cats pool;
    for (const auto& cat : cats) pool.emplace(cat.id,&cat);
    const BreedingRooms both{true,true,false};
    const std::vector pairs{Candidate(3,4,7,0,0.0),Candidate(1,2,7,0,0.0)};
    auto pick = SelectBreeders(pairs,pool,{},{},both);
    assert(pick.core == &pairs[1] && pick.wash == &pairs[0]);
    const std::vector conflict{Candidate(1,2,7,1,0.0),Candidate(2,3,7,0,0.0),Candidate(1,4,5,0,0.0)};
    pick = SelectBreeders(conflict,pool,{},{},both);
    assert(pick.core == &conflict[1] && pick.wash == &conflict[2]);
    // 3+4 互补，后代保留两项亲本 7 和三个新 7，允许 A 房受限回交。
    cats[3].genetic_stats.values = {5,5,5,7,7,7,7};
    cats[4].genetic_stats.values = {7,7,5,7,7,7,5};
    snapshot::PedigreeEntry row{5,3,4,0.0};
    Pedigree pedigree{{5,&row}};
    std::vector back{Candidate(3,5,6,2,0.25)};
    pick = SelectBreeders(back,pool,pedigree,{},both);
    assert(!pick.core && pick.wash == &back[0] && pick.backcross);
    for (auto v : {0.44, -0.1, std::numeric_limits<double>::quiet_NaN()}) {
        back[0].offspring_inbreeding_coefficient = v;
        assert(!SelectBreeders(back,pool,pedigree,{},both).wash);
    }
    back[0].offspring_inbreeding_coefficient = 0.25;
    cats[4].genetic_stats = cats[2].genetic_stats;
    assert(!SelectBreeders(back,pool,pedigree,{},both).wash);
}

int main() {
    TestBreedingStages();
    TestSeeds();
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
    auto before_birth = all;
    before_birth.erase(5);  // 5 号是 2 和 4 已成功生出的全七后代。
    auto selected = SelectBreeders(first, before_birth, pedigree, coi, {true, true, true});
    assert(selected.wash == &first[1] && selected.wash_step == 1);
    assert(!selected.stable_core);

    // 半血与另一侧配对；真实 COI 必须有下降，不能回配原亲本。
    const std::vector second{Candidate(1, 4, 7, 6, 0.25), Candidate(2, 4, 7, 6, 0.125),
        Candidate(3, 4, 7, 3, 0.25), Candidate(1, 3, 7, 3, 0.0)};
    selected = SelectBreeders(second, before_birth, pedigree, coi, {true, true, false});
    assert(selected.wash == &second[1] && selected.wash_step == 2);
    assert(!selected.prescreen);

    // 半血本身达到全七时可以直接进核心房，不被同一个洗血计划抢走。
    const std::vector third{Candidate(2, 11, 7, 7, 0.125)};
    selected = SelectBreeders(third, all, pedigree, coi, {true, true, true});
    assert(selected.core == &third[0] && selected.stable_core && !selected.wash);

    auto unrelated = Cat(12, 7);
    all.emplace(12, &unrelated);
    const std::vector overlap{third[0], Candidate(2, 12, 7, 7, 0.0)};
    selected = SelectBreeders(overlap, all, pedigree, coi, {true, true, false});
    assert(selected.stable_core && selected.core == &overlap[1] && !selected.wash);
    const std::vector partial{second[1], overlap[1]};
    before_birth.emplace(12, &unrelated);
    selected = SelectBreeders(partial, before_birth, pedigree, coi, {true, true, false});
    assert(selected.stable_core && selected.core == &partial[1] && !selected.wash);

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
