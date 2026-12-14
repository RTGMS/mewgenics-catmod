#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "solver.h"
#include "five_room_furniture_profile.h"

typedef unsigned char byte;
typedef unsigned long long ULONGLONG;
static unsigned char room_data[CATMOD_PROFILE_COUNT][192];
static struct {
    void* owner;
    void* scene;
    uint64_t generation;
    unsigned count;
    int modal, catmod_status;
    byte* rooms[CATMOD_PROFILE_COUNT];
} ui_state;
static const CatModFurnitureProfile* catmod_profile;
static AFProblem problem;
static AFSearch search;
static byte* plan_room;
static double actual[CATMOD_PROFILE_COUNT][AF_STATS], suppression[CATMOD_PROFILE_COUNT];
static int plan_worker, plan_cancel, plan_ready, refresh_pending, undo_ready;
static int include_utilities, catmod_mode, catmod_skip;
static int simulate_moves;
static unsigned fill_count;
static int loose_comfort_items;
static int applied, rolled_back, live = 1;
static ULONGLONG clock_ms;
static char ui_status[180];
static struct { const char* name; const char* room; } current[] = {
    {CATMOD_FOOD_BOX, CATMOD_STRAY_ROOM}, {"chair", ""}, {CATMOD_FOOD_BOX, CATMOD_CORE_ROOM}
};

/** 模拟整理完成后读取游戏库存。 */
static int capture(void* items, unsigned* n, void** inventory) {
    assert(items == current && inventory);
    *n = sizeof(current) / sizeof(current[0]);
    return 1;
}

static ULONGLONG GetTickCount64(void) { return clock_ms; }
static void InterlockedExchange(int* target, int value) { *target = value; }
static void report(const char* message) { snprintf(ui_status, sizeof(ui_status), "%s", message); }
static int ui_live(void) { return live; }
static int integer(const void* event, size_t offset) {
    int value;
    memcpy(&value, (const byte*)event + offset, sizeof(value));
    return value;
}
static int string(const byte* name, char result[128]) {
    snprintf(result, 128, "%s", (const char*)name);
    return 1;
}
static int room_stats(byte* room, double stats[AF_STATS]) {
    for (unsigned i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        if (room != room_data[i]) continue;
        memcpy(stats, actual[i], sizeof(actual[i]));
        if (catmod_profile) stats[catmod_profile->suppression_axis] = suppression[i];
        return 1;
    }
    return 0;
}
static void catmod_room_settings(AFProblem* layout, const AFLayout* initial);

static void preview(void* ui, const char* room, unsigned stats, unsigned targets,
                    const double minimum[AF_STATS], unsigned caps, const double maximum[AF_STATS]) {
    assert(ui == ui_state.owner && !strcmp(room, catmod_profile->room));
    assert(include_utilities);
    plan_room = room_data[catmod_profile - catmod_profiles];
    problem.selected = stats;
    problem.targets = targets;
    problem.caps = caps;
    memcpy(problem.minimum, minimum, sizeof(problem.minimum));
    memcpy(problem.maximum, maximum, sizeof(problem.maximum));
    const AFLayout initial = {0};
    problem.count = loose_comfort_items;
    for (int i = 0; i < problem.count; ++i) problem.shape[i].stats[CM_COMFORT] = 2;
    catmod_room_settings(&problem, &initial);
    plan_cancel = plan_ready = 0;
    if (catmod_mode == CM_RELEASE) {
        catmod_skip = !simulate_moves || catmod_profile != &catmod_profiles[CM_WASH];
        plan_ready = !catmod_skip;
        return;
    }
    if (catmod_mode == CM_TOP_UP) {
        if (!simulate_moves) {
            catmod_skip = 1;
            return;
        }
        // 补位顺序必须让右房先于培育房使用阁楼装不下的箱子。
        static const unsigned expected[] = {CM_STRAY, CM_COMBAT, CM_MUTATION_ROOM, CM_WASH, CM_CORE};
        assert(fill_count < CATMOD_PROFILE_COUNT && catmod_profile == &catmod_profiles[expected[fill_count]]);
        ++fill_count;
    }
    plan_worker = 1;
}
static void apply_plan(void* ui) {
    assert(ui == ui_state.owner && plan_ready);
    ++applied;
    const size_t i = (size_t)(catmod_profile - catmod_profiles);
    const int axis = catmod_profile->suppression_axis;
    suppression[i] = search.best.stats[axis];
    for (int j = 0; j < AF_STATS; ++j)
        if (j != axis) actual[i][j] = search.best.stats[j];
    refresh_pending = undo_ready = 1;
    report("Layout applied.");
}
/** 模拟家具原生撤销入口。 */
static void undo(void* ui) {
    assert(ui == ui_state.owner && undo_ready);
    ++rolled_back;
    undo_ready = 0;
}
static void control_hide(int* control) { (void)control; }
static void control_show(int* control, const char* symbol, double x, double y, double scale, int layer) {
    (void)control; (void)symbol; (void)x; (void)y; (void)scale; (void)layer;
}
static void control_text(int* control, int index, const char* label, const char* text) {
    (void)control; (void)index; (void)label; (void)text;
}

#include "five_room_furniture.h"

/** 用家具原生回调的替身模拟一次按键。 */
static void key(int type, int value) {
    byte event[64] = {0};
    memcpy(event + 0x18, &value, sizeof(value));
    assert(catmod_furniture_input(type, event, live));
}

/** 保持游戏 UI 帧推进，搜索在单独测试步骤完成。 */
static void tick(void) {
    for (int i = 0; i < 16; ++i) {
        clock_ms += 16;
        catmod_furniture_tick(ui_state.owner);
        if (!catmod_furniture.active || catmod_furniture.phase || plan_worker || refresh_pending) return;
    }
    assert(0 && "房间阶段未推进");
}

/** 返回已达到数值目标的布局，或模拟禁育家具不存在。 */
static void complete_search(int allow_suppression) {
    assert(plan_worker && catmod_profile);
    plan_worker = 0;
    plan_ready = 1;
    memcpy(search.best.stats, problem.minimum, sizeof(problem.minimum));
    if (!allow_suppression && catmod_profile->prefer_suppression)
        search.best.stats[catmod_profile->suppression_axis] = 0;
}

/** 验证逐间应用、库存不足降级，以及当前房真实数值不符的撤销。 */
int main(void) {
    ui_state.owner = &ui_state.owner;
    ui_state.scene = &ui_state.scene;
    ui_state.generation = 1;
    ui_state.count = CATMOD_PROFILE_COUNT;
    for (unsigned i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        ui_state.rooms[i] = room_data[i];
        strcpy((char*)room_data[i] + 0x40, catmod_profiles[i].room);
    }
    key(768, 65);
    key(768, 65);
    key(769, 65);
    tick();
    for (int i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        assert(!include_utilities);
        complete_search(1);
        tick();
        assert(refresh_pending && applied == i + 1);
        refresh_pending = 0;
        tick();
    }
    assert(!catmod_furniture.active && catmod_profile == NULL && applied == CATMOD_PROFILE_COUNT);
    assert(!strstr(ui_status, "未达标") && !strstr(ui_status, "食物箱"));
    current[2].room = "";

    include_utilities = 1;
    key(768, 65);
    key(769, 65);
    tick();
    for (int i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        complete_search(i != CM_MUTATION_ROOM);
        tick();
        if (i == CM_CORE) actual[i][CM_STIMULATION] = 8;
        refresh_pending = 0;
        tick();
    }
    assert(!catmod_furniture.active && applied == CATMOD_PROFILE_COUNT * 2);
    assert(strstr(ui_status, "1 个食物箱未放置"));
    assert(strstr(ui_status, "E 房缺禁育") && strstr(ui_status, "未达标"));
    assert(include_utilities);

    key(768, 65);
    tick();
    key(768, 41);
    assert(!catmod_furniture.active && plan_cancel);
    plan_worker = 0;
    key(769, 41);
    key(768, 65);
    assert(!catmod_furniture.active);
    key(769, 65);

    key(768, 65);
    key(769, 65);
    tick();
    complete_search(1);
    tick();
    suppression[CM_CORE] = 1;
    refresh_pending = 0;
    tick();
    assert(!catmod_furniture.active && rolled_back == 1);

    key(768, 65);
    key(769, 65);
    tick();
    // 提交后取消：必须复查，失败时仍然撤销，成功时不开始下一间。
    for (int fail = 0; fail <= 1; ++fail) {
        complete_search(1);
        tick();
        assert(refresh_pending);
        key(768, 41);
        key(769, 41);
        tick();
        assert(catmod_furniture.active && catmod_profile && !plan_worker);
        suppression[CM_CORE] = fail;
        refresh_pending = 0;
        tick();
        assert(!catmod_furniture.active && !plan_worker && !catmod_profile);
        assert(rolled_back == 1 + fail);
        assert(strstr(ui_status, fail ? "复查失败" : "已取消"));
        key(768, 65);
        key(769, 65);
        tick();
    }
    ui_state.generation++;
    tick();
    assert(!catmod_furniture.active && plan_cancel && applied == CATMOD_PROFILE_COUNT * 2 + 3);

    // A 已有 4 点舒适，B 首轮只能用到 8，回到 B 时解除额度并复查最终结果。
    plan_worker = 0;
    loose_comfort_items = 6;
    actual[CM_WASH][CM_COMFORT] = 4;
    key(768, 65);
    key(769, 65);
    tick();
    const unsigned order[] = {CM_CORE, CM_WASH, CM_CORE, CM_COMBAT, CM_MUTATION_ROOM, CM_STRAY};
    for (unsigned i = 0; i < sizeof(order) / sizeof(order[0]); ++i) {
        assert(catmod_profile == &catmod_profiles[order[i]]);
        assert(!!(problem.caps & CM_BIT(CM_COMFORT)) == (i == 0));
        if (i == 0) {
            assert(problem.minimum[CM_COMFORT] == 8);
            assert(problem.maximum[CM_COMFORT] > 8 && problem.maximum[CM_COMFORT] < 9);
        } else if (i <= 2) {
            assert(problem.minimum[CM_COMFORT] == 10);
        }
        complete_search(1);
        if (i == 0) search.best.stats[CM_STIMULATION] = 15;
        tick();
        refresh_pending = 0;
        tick();
    }
    assert(!catmod_furniture.active && catmod_furniture.applied == CATMOD_PROFILE_COUNT);
    assert(!catmod_furniture.shortfalls && actual[CM_CORE][CM_COMFORT] == 10);

    // A 回收一次，优化五间，补位只提交有新增家具的那一间。
    const int previous = applied;
    simulate_moves = 1;
    loose_comfort_items = 0;
    key(768, 65);
    key(769, 65);
    tick();
    assert(catmod_mode == CM_RELEASE && plan_ready && !plan_worker && !problem.caps);
    tick();
    assert(refresh_pending);
    refresh_pending = 0;
    tick();
    for (int i = 0; i < 2 * CATMOD_PROFILE_COUNT; ++i) {
        assert(catmod_mode == (i < CATMOD_PROFILE_COUNT ? CM_OPTIMIZE : CM_TOP_UP));
        complete_search(1);
        search.best.used = catmod_mode == CM_TOP_UP && catmod_furniture.index == CM_COMBAT;
        tick();
        if (refresh_pending) {
            refresh_pending = 0;
            tick();
        }
    }
    assert(!catmod_furniture.active && fill_count == CATMOD_PROFILE_COUNT);
    assert(applied == previous + CATMOD_PROFILE_COUNT + 2);
}
