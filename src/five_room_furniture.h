/* 运行于 Auto Furniture 自己的更新线程。每间使用原生布局验证及回滚。 */
static struct {
    void* owner;
    void* scene;
    uint64_t generation;
    unsigned index, applied, shortfalls;
    int active, phase;
    ULONGLONG tick, status_until;
} catmod_furniture;
static int catmod_furniture_key;

/* 完成或取消后恢复原版逐间优化的数值轴。 */
static void catmod_furniture_finish(const char* message) {
    if (catmod_furniture.active && plan_worker) InterlockedExchange(&plan_cancel, 1);
    catmod_furniture.active = 0;
    catmod_profile = NULL;
    plan_ready = 0;
    catmod_furniture.status_until = GetTickCount64() + 12000;
    report(message);
}

/* 预先确认报告中的五个房间都已解锁，而且属于当前家具场景。 */
static int catmod_furniture_rooms(void) {
    if (ui_state.count < CATMOD_PROFILE_COUNT) return 0;
    unsigned found = 0;
    for (unsigned i = 0; i < ui_state.count; ++i) {
        char name[128];
        if (!string(ui_state.rooms[i] + 0x40, name)) return 0;
        for (unsigned j = 0; j < CATMOD_PROFILE_COUNT; ++j) {
            if (strcmp(name, catmod_profiles[j].room)) continue;
            if (found & (1u << j)) return 0;
            found |= 1u << j;
        }
    }
    return found == (1u << CATMOD_PROFILE_COUNT) - 1;
}

/* C 房吸引目标扣掉其他房间已经贡献的吸引，避免白占家具。 */
static double catmod_combat_appeal(void) {
    double target = CATMOD_SKIP_STRAY_APPEAL;
    for (unsigned i = 0; i < ui_state.count; ++i) {
        char name[128];
        double stats[AF_STATS];
        if (string(ui_state.rooms[i] + 0x40, name) && strcmp(name, CATMOD_COMBAT_ROOM) &&
            room_stats(ui_state.rooms[i], stats)) target -= stats[CM_APPEAL];
    }
    return fmax(0.0, target);
}

/* 处理房间搜索、原生应用和应用后的复查。失败时停在当前房。 */
static void catmod_furniture_tick(void* ui) {
    if (!catmod_furniture.active) return;
    const ULONGLONG now = GetTickCount64();
    if (ui != catmod_furniture.owner || ui_state.scene != catmod_furniture.scene ||
        ui_state.generation != catmod_furniture.generation || !ui_live() ||
        now - catmod_furniture.tick > 5000) {
        catmod_furniture_finish("五房整理已停止：家具场景发生变化。");
        return;
    }
    catmod_furniture.tick = now;
    if (plan_worker || refresh_pending) return;
    if (catmod_furniture.phase == 2) {
        if (!undo_ready) {
            catmod_furniture_finish("五房整理已停止：房间摆放复查失败，请查看日志。");
            return;
        }
        ++catmod_furniture.applied;
        ++catmod_furniture.index;
        catmod_furniture.phase = 0;
    }
    if (catmod_furniture.index == CATMOD_PROFILE_COUNT) {
        catmod_furniture_finish(catmod_furniture.shortfalls
            ? "五房家具已整理；库存或空间不足，部分数值目标未达成。"
            : "五房家具已整理。退出家具模式后可一键整理猫舍。");
        return;
    }
    const CatModFurnitureProfile* profile = &catmod_profiles[catmod_furniture.index];
    if (catmod_furniture.phase == 0) {
        double minimum[AF_STATS];
        const double maximum[AF_STATS] = {0};
        memcpy(minimum, profile->minima, sizeof(minimum));
        if (!strcmp(profile->room, CATMOD_COMBAT_ROOM)) minimum[CM_APPEAL] = catmod_combat_appeal();
        catmod_profile = profile;
        preview(ui, profile->room, profile->selected, profile->targets, minimum, profile->caps, maximum);
        if (plan_worker) {
            catmod_furniture.phase = 1;
            return;
        }
    } else if (plan_ready && af_within_caps(&problem, search.best.stats) &&
               (!profile->suppression_required || search.best.stats[profile->suppression_axis] > CATMOD_BREED_SUPPRESSION)) {
        for (int i = 0; i < AF_STATS; ++i)
            if ((problem.targets & CM_BIT(i)) && search.best.stats[i] + 1e-8 < problem.minimum[i]) {
                ++catmod_furniture.shortfalls;
                break;
            }
        apply_plan(ui);
        if (refresh_pending && undo_ready && !strcmp(ui_status, "Layout applied.")) {
            catmod_furniture.phase = 2;
            return;
        }
    }
    char message[180];
    snprintf(message, sizeof(message), "%s 未完成，已整理 %u 间。详见日志。",
        profile->room, catmod_furniture.applied);
    catmod_furniture_finish(message);
}

/* 仅在家具模式无其他操作时响应；按键自动重复不会再次启动。 */
static int catmod_furniture_input(int type, void* event) {
    if (type == 768 || type == 769) {
        const int key = integer(event, 0x18);
        if (type == 769 && key == catmod_furniture_key) {
            catmod_furniture_key = 0;
            return 1;
        }
        if (type == 768 && (key == 65 || key == 41)) {
            if (key == catmod_furniture_key) return 1;
            if (catmod_furniture.active) {
                catmod_furniture_key = key;
                catmod_furniture_finish("五房整理已取消；已完成的房间保留。");
                return 1;
            }
            if (key == 65 && !ui_state.modal && !plan_worker && !refresh_pending) {
                catmod_furniture_key = key;
                if (!catmod_furniture_rooms()) {
                    catmod_furniture_finish("请先解锁报告需要的五间房。");
                    return 1;
                }
                memset(&catmod_furniture, 0, sizeof(catmod_furniture));
                catmod_furniture.owner = ui_state.owner;
                catmod_furniture.scene = ui_state.scene;
                catmod_furniture.generation = ui_state.generation;
                catmod_furniture.tick = GetTickCount64();
                catmod_furniture.active = 1;
                return 1;
            }
        }
    }
    return catmod_furniture.active && ((type >= 768 && type <= 771) || (type >= 1024 && type <= 1027));
}

/* 在原有家具 UI 上给出进度，家具模式退出后随场景一同隐藏。 */
static void catmod_furniture_status(double x, double y, double scale) {
    if (!catmod_furniture.active && GetTickCount64() >= catmod_furniture.status_until) {
        control_hide(&ui_state.catmod_status);
        return;
    }
    char message[180];
    if (catmod_furniture.active) {
        snprintf(message, sizeof(message), "正在整理家具 %u／%u · Esc 取消",
            catmod_furniture.applied, (unsigned)CATMOD_PROFILE_COUNT);
    } else {
        snprintf(message, sizeof(message), "%s", ui_status);
    }
    control_show(&ui_state.catmod_status, "AFCatModStatus", x + 60 * scale, y - 47 * scale, scale, 42);
    control_text(&ui_state.catmod_status, 0, "hint", message);
}
