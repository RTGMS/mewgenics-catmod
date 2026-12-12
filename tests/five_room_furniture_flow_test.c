#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "five_room_furniture_profile.h"
#include "solver.h"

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
static int applied, rolled_back, live = 1;
static ULONGLONG clock_ms;
static char ui_status[180];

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
static void preview(void* ui, const char* room, unsigned stats, unsigned targets,
                    const double minimum[AF_STATS], unsigned caps, const double maximum[AF_STATS]) {
    assert(ui == ui_state.owner && !strcmp(room, catmod_profile->room));
    plan_room = room_data[catmod_profile - catmod_profiles];
    problem.selected = stats;
    problem.targets = targets;
    problem.caps = caps;
    memcpy(problem.minimum, minimum, sizeof(problem.minimum));
    memcpy(problem.maximum, maximum, sizeof(problem.maximum));
    plan_worker = 1;
    plan_cancel = plan_ready = 0;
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
    clock_ms += 16;
    catmod_furniture_tick(ui_state.owner);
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
        complete_search(1);
        tick();
        assert(refresh_pending && applied == i + 1);
        refresh_pending = 0;
        tick();
    }
    assert(!catmod_furniture.active && catmod_profile == NULL && applied == CATMOD_PROFILE_COUNT);
    assert(!strstr(ui_status, "未达标"));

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
    assert(strstr(ui_status, "E 房缺禁育") && strstr(ui_status, "未达标"));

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
}
