#include <assert.h>
#include <string.h>

#include "solver.h"
#include "five_room_furniture_profile.h"

/* 布局和搜索状态较大，复用静态内存以适配 Windows 默认栈大小。 */
static AFProblem problem;
static AFSearch search;

/** 生成只有一排可用空间的房间，各家具均占一格。 */
static void setup_room(unsigned index, int width, int count) {
    const CatModFurnitureProfile* profile = &catmod_profiles[index];
    memset(&problem, 0, sizeof(problem));
    problem.width = width;
    problem.height = 1;
    problem.count = count;
    problem.selected = profile->selected;
    problem.targets = profile->targets;
    problem.caps = profile->caps;
    memcpy(problem.minimum, profile->minima, sizeof(problem.minimum));
    for (int i = 0; i < count; ++i) {
        problem.shape[i].cells[0] = (AFCell){0, 0, 1};
        problem.shape[i].count = problem.shape[i].solid = 1;
    }
}

/** 按原版顺序搜索、补功能家具，并重新检查所有摆放坐标。 */
static void solve(unsigned index) {
    catmod_suppression_limit(&problem, &catmod_profiles[index]);
    assert(af_start(&problem, &search, NULL));
    for (int i = 0; i < 100; ++i) af_step(&problem, &search);
    catmod_fill_gaps(&problem, &search);
    assert(af_rebuild(&problem, &search.best, search.grid, 0));
    assert(af_within_caps(&problem, search.best.stats));
}

/** 数值已达标时仍应使用能改善房间的家具，并填入功能家具。 */
static void test_extra_furniture(unsigned index) {
    setup_room(index, 3, 3);
    memcpy(problem.base, problem.minimum, sizeof(problem.base));
    problem.shape[0].stats[CM_HEALTH] = 2;
    problem.shape[1].stats[CM_STIMULATION] = 3;
    problem.shape[2].utility = 1;
    solve(index);
    assert(search.best.used == 3);
    assert(search.best.stats[CM_HEALTH] == problem.minimum[CM_HEALTH] + 2);
    assert(search.best.stats[CM_STIMULATION] == problem.minimum[CM_STIMULATION] + 3);
}

/** 两间各从 3 点起步，共用闲置家具，超过目标后仍可继续提升。 */
static void test_shared_comfort(void) {
    AFLayout initial = {0};
    setup_room(CM_CORE, 8, 8);
    memcpy(problem.base, problem.minimum, sizeof(problem.base));
    problem.base[CM_COMFORT] = 3;
    for (int i = 0; i < problem.count; ++i) problem.shape[i].stats[CM_COMFORT] = 2;
    assert(catmod_share_comfort(&problem, &initial, 3));
    solve(CM_CORE);
    assert(search.best.used == 4);
    assert(search.best.stats[CM_COMFORT] == 11);

    const int remaining = problem.count - search.best.used;
    setup_room(CM_WASH, 8, remaining);
    memcpy(problem.base, problem.minimum, sizeof(problem.base));
    problem.base[CM_COMFORT] = 3;
    for (int i = 0; i < remaining; ++i) problem.shape[i].stats[CM_COMFORT] = 2;
    solve(CM_WASH);
    assert(search.best.used == remaining);
    assert(search.best.stats[CM_COMFORT] == 11);

    setup_room(CM_CORE, 8, 8);
    memcpy(problem.base, problem.minimum, sizeof(problem.base));
    problem.base[CM_COMFORT] = 3;
    for (int i = 0; i < problem.count; ++i) problem.shape[i].stats[CM_COMFORT] = 2;
    assert(!catmod_share_comfort(&problem, &initial, 20));
    solve(CM_CORE);
    assert(search.best.used == 8 && search.best.stats[CM_COMFORT] == 19);

    // 只有两件 +2 时，先保证至少一间能配种。
    setup_room(CM_CORE, 2, 2);
    problem.shape[0].stats[CM_COMFORT] = problem.shape[1].stats[CM_COMFORT] = 2;
    assert(!catmod_share_comfort(&problem, &initial, 0));
    solve(CM_CORE);
    assert(search.best.stats[CM_COMFORT] == 4);

    // 总共四件 +2，首轮保留一半给 A，两间都能超过保底值。
    setup_room(CM_CORE, 4, 4);
    for (int i = 0; i < problem.count; ++i) problem.shape[i].stats[CM_COMFORT] = 2;
    assert(catmod_share_comfort(&problem, &initial, 0));
    solve(CM_CORE);
    assert(search.best.used == 2 && search.best.stats[CM_COMFORT] == 4);
    setup_room(CM_WASH, 4, 2);
    problem.shape[0].stats[CM_COMFORT] = problem.shape[1].stats[CM_COMFORT] = 2;
    solve(CM_WASH);
    assert(search.best.used == 2 && search.best.stats[CM_COMFORT] == 4);

    // B 已经能配种，唯一的闲置大件留给舒适不足的 A。
    setup_room(CM_CORE, 1, 1);
    problem.base[CM_COMFORT] = 5;
    problem.shape[0].stats[CM_COMFORT] = 4;
    assert(catmod_share_comfort(&problem, &initial, 0));
    solve(CM_CORE);
    assert(search.best.used == 0);
}

/** 原版补空位时可放无属性装饰，排除会降低舒适度或造成禁育的物件。 */
static void test_gap_fill(void) {
    setup_room(CM_WASH, 5, 5);
    memcpy(problem.base, problem.minimum, sizeof(problem.base));
    for (int i = 0; i < problem.count; ++i) problem.shape[i].utility = 1;
    problem.shape[0].stats[CM_COMFORT] = 5;
    problem.shape[3].stats[CM_COMFORT] = -1;
    problem.shape[4].stats[catmod_profiles[CM_WASH].suppression_axis] = 1;
    solve(CM_WASH);
    assert(search.best.used == 3 && search.best.stats[CM_COMFORT] == CATMOD_BREEDING_COMFORT + 5);
    assert(!search.best.placement[3].used && !search.best.placement[4].used);
}

/** 库存首件占两格，横放后无法塞入三格大件。换顺序应能填满三格。 */
static void test_fill_order(void) {
    setup_room(CM_COMBAT, 3, 2);
    catmod_suppression_limit(&problem, &catmod_profiles[CM_COMBAT]);
    for (int i = 0; i < 2; ++i) {
        AFShape* item = &problem.shape[i];
        item->utility = 1;
        item->solid = item->count = i + 2;
        for (int x = 0; x < item->count; ++x) item->cells[x] = (AFCell){x, 0, 1};
    }
    assert(af_start(&problem, &search, NULL));
    af_fill_utilities(&problem, &search);
    assert(catmod_coverage(&problem, &search.best) == 2);
    assert(af_start(&problem, &search, NULL));
    catmod_fill_gaps(&problem, &search);
    assert(af_rebuild(&problem, &search.best, search.grid, 0));
    assert(catmod_coverage(&problem, &search.best) == 3);

    // 只补空位时已有两格家具原位保留，不能换成三格大件。
    AFLayout existing = {0};
    existing.placement[0] = (AFPlacement){0, 0, 1, 1, 1};
    assert(af_start(&problem, &search, &existing));
    catmod_fill_gaps(&problem, &search);
    assert(search.best.placement[0].used && !search.best.placement[1].used);
}

/** 旧布局中食物箱转到阁楼，原有支撑和禁育雕像保留。 */
static void test_storage(void) {
    unsigned char boxes[AF_ITEMS] = {1};
    AFLayout existing = {0};
    setup_room(CM_WASH, 4, 4);
    problem.base[CM_COMFORT] = 3;
    for (int i = 0; i < 4; ++i) existing.placement[i] = (AFPlacement){i, 0, 1, 1, 1};
    problem.shape[1].stats[CM_STIMULATION] = 3;
    problem.shape[2].stats[CM_COMFORT] = 2;
    problem.shape[2].cells[0].value = 2;
    problem.shape[3].stats[CM_MUTATION] = 1;
    problem.shape[3].cells[1] = (AFCell){1, 0, 3};
    problem.shape[3].count = 2;
    existing.placement[3].sx = -1;
    assert(af_start(&problem, &search, &existing));
    assert(catmod_release_items(&problem, &search, CM_WASH, boxes) == 1);
    assert(search.best.used == 3 && !search.best.placement[0].used);
    assert(af_start(&problem, &search, &existing));
    assert(catmod_release_items(&problem, &search, CM_STRAY, boxes) == 1);
    assert(search.best.used == 3 && !search.best.placement[1].used);
    assert(search.best.placement[0].used && search.best.placement[2].used && search.best.placement[3].used);

    // 两件舒适家具合计 6，最多调出一件。兼有刺激和唯一健康加成的家具要留下。
    setup_room(CM_STRAY, 3, 3);
    problem.shape[0].stats[CM_COMFORT] = problem.shape[1].stats[CM_COMFORT] = 3;
    problem.shape[2].stats[CM_HEALTH] = 1;
    problem.shape[2].stats[CM_STIMULATION] = 5;
    problem.shape[2].cells[0].value = 1;
    boxes[0] = 0;
    assert(af_start(&problem, &search, &existing));
    assert(catmod_release_items(&problem, &search, CM_STRAY, boxes) == 1);
    assert(search.best.used == 2 && search.best.stats[CM_COMFORT] == 3);
    assert(search.best.placement[2].used && search.best.stats[CM_HEALTH] == 1);

    // 阁楼只有两格，优先选择两个储粮箱，不能把刺激家具挤进来。
    setup_room(CM_STRAY, 2, 3);
    problem.shape[0].stats[CM_STIMULATION] = 5;
    problem.shape[1].stats[CM_APPEAL] = problem.shape[2].stats[CM_APPEAL] = 40;
    catmod_storage_goal(&problem);
    assert(problem.minimum[CM_APPEAL] == 80);
    solve(CM_STRAY);
    assert(search.best.used == 2 && search.best.stats[CM_APPEAL] == 80);
}

/** A、B、D 禁止禁育，C、E 有空位时也只需一份禁育。 */
static void test_suppression(unsigned index) {
    const CatModFurnitureProfile* profile = &catmod_profiles[index];
    const int axis = profile->suppression_axis;
    setup_room(index, 3, 3);
    problem.shape[0].stats[axis] = 1;
    problem.shape[1].stats[axis] = 1;
    problem.shape[2].stats[CM_HEALTH] = 1;
    solve(index);
    const int expected = index == CM_COMBAT || index == CM_MUTATION_ROOM;
    assert(search.best.stats[axis] == expected);
    assert(search.best.used == expected + 1);
    if (!expected) return;

    setup_room(index, 1, 1);
    problem.shape[0].stats[axis] = 2;
    solve(index);
    assert(search.best.stats[axis] == 2);

    setup_room(index, 1, 1);
    problem.base[axis] = 2;
    problem.shape[0].stats[axis] = 1;
    solve(index);
    assert(search.best.stats[axis] == 2 && !search.best.used);
}

int main(void) {
    assert(CATMOD_PROFILE_COUNT == 5);
    assert(!strcmp(catmod_profiles[CM_CORE].room, "Floor1_Large"));
    assert(!strcmp(catmod_profiles[CM_WASH].room, "Floor2_Small"));
    assert(!strcmp(catmod_profiles[CM_STRAY].room, "Attic"));
    test_storage();
    test_fill_order();
    test_shared_comfort();
    test_gap_fill();
    for (unsigned i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        for (unsigned j = 0; j < i; ++j)
            assert(strcmp(catmod_profiles[i].room, catmod_profiles[j].room));
        test_extra_furniture(i);
        test_suppression(i);
    }
}
