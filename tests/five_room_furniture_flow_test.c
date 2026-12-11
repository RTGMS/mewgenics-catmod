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
static int plan_worker, plan_cancel, plan_ready, refresh_pending, undo_ready;
static int applied, live = 1;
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
    (void)room;
    memset(stats, 0, sizeof(double) * AF_STATS);
    return 1;
}
static void preview(void* ui, const char* room, unsigned stats, unsigned targets,
                    const double minimum[AF_STATS], unsigned caps, const double maximum[AF_STATS]) {
    assert(ui == ui_state.owner && !strcmp(room, catmod_profile->room));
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
    refresh_pending = undo_ready = 1;
    report("Layout applied.");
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
    assert(catmod_furniture_input(type, event));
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
    if (!allow_suppression && catmod_profile->suppression_required)
        search.best.stats[catmod_profile->suppression_axis] = 0;
}

/** 逐间验证成功，以及缺少必需家具和更换场景后的停止行为。 */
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

    key(768, 65);
    key(769, 65);
    tick();
    for (int i = 0; i < 2; ++i) {
        complete_search(1);
        tick();
        refresh_pending = 0;
        tick();
    }
    assert(!strcmp(catmod_profile->room, CATMOD_COMBAT_ROOM));
    complete_search(0);
    tick();
    assert(!catmod_furniture.active && applied == CATMOD_PROFILE_COUNT + 2);

    key(768, 65);
    key(769, 65);
    tick();
    ui_state.generation++;
    tick();
    assert(!catmod_furniture.active && plan_cancel && applied == CATMOD_PROFILE_COUNT + 2);
}
