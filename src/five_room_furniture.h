/* 运行于 Auto Furniture 自己的更新线程。每间使用原生布局验证及回滚。 */
static struct {
    void* owner;
    void* scene;
    uint64_t generation;
    unsigned index, applied, missing_suppression;
    unsigned shortfalls, step;
    int original_used;
    double wash_comfort;
    int refill_core;
    int active, phase, cancel_after_verify;
    ULONGLONG tick, status_until;
} catmod_furniture;
static int catmod_f8_down, catmod_escape_down;

/* 原版读取完当前房和闲置物品后，仅调整本次搜索的属性边界。 */
static void catmod_room_settings(AFProblem* layout, const AFLayout* initial) {
    if (!catmod_profile) return;
    if (catmod_mode == CM_RELEASE) {
        layout->caps = 0;
        return;
    }
    catmod_suppression_limit(layout, catmod_profile);
    if (catmod_mode == CM_TOP_UP) {
        catmod_furniture.original_used = 0;
        for (int i = 0; i < layout->count; ++i)
            catmod_furniture.original_used += !!initial->placement[i].used;
        return;
    }
    if (catmod_profile == &catmod_profiles[CM_STRAY]) catmod_storage_goal(layout);
    if (catmod_profile == &catmod_profiles[CM_CORE] && !catmod_furniture.refill_core)
        catmod_furniture.refill_core = catmod_share_comfort(layout, initial, catmod_furniture.wash_comfort);
}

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
            if (j == CM_WASH) {
                double stats[AF_STATS];
                if (!room_stats(ui_state.rooms[i], stats)) return 0;
                catmod_furniture.wash_comfort = stats[CM_COMFORT];
            }
            found |= 1u << j;
        }
    }
    return found == (1u << CATMOD_PROFILE_COUNT) - 1;
}

/* 读取全屋吸引，可排除待战房来计算还需补多少。 */
static int catmod_house_appeal(const char* exclude, double* total) {
    *total = 0;
    for (unsigned i = 0; i < ui_state.count; ++i) {
        char name[128];
        double stats[AF_STATS];
        if (!string(ui_state.rooms[i] + 0x40, name)) return 0;
        if (exclude && !strcmp(name, exclude)) continue;
        if (!room_stats(ui_state.rooms[i], stats)) return 0;
        *total += stats[CM_APPEAL];
    }
    return isfinite(*total);
}

/* 以刷新后的实际库存为准，避免调配后遗漏食物箱却提示全部完成。 */
static int catmod_unused_boxes(void) {
    unsigned n = 0;
    void* inventory = NULL;
    if (!capture(current, &n, &inventory)) return -1;
    int unused = 0;
    for (unsigned i = 0; i < n; ++i)
        if (!current[i].room[0] && !strcmp(current[i].name, CATMOD_FOOD_BOX)) ++unused;
    return unused;
}

/* 原生位置复查通过后，记录游戏实际计算的效果。 */
static int catmod_furniture_verify(void* ui, const CatModFurnitureProfile* profile) {
    if (!undo_ready) return 0;
    double stats[AF_STATS];
    int current = 0;
    for (unsigned i = 0; i < ui_state.count; ++i)
        if (ui_state.rooms[i] == plan_room) current = 1;
    if (!current || !room_stats(plan_room, stats) || !af_within_caps(&problem, stats)) {
        undo(ui);
        return 0;
    }
    if (catmod_mode == CM_RELEASE) return 1;
    catmod_furniture.missing_suppression &= ~CM_BIT(catmod_furniture.index);
    if (profile->prefer_suppression && stats[profile->suppression_axis] <= CATMOD_BREED_SUPPRESSION)
        catmod_furniture.missing_suppression |= 1u << catmod_furniture.index;
    const unsigned local_targets = catmod_furniture.index == CM_COMBAT || catmod_furniture.index == CM_STRAY
        ? problem.targets & ~CM_BIT(CM_APPEAL) : problem.targets;
    catmod_furniture.shortfalls &= ~CM_BIT(catmod_furniture.index);
    for (int i = 0; i < AF_STATS; ++i)
        if (i != profile->suppression_axis && (local_targets & CM_BIT(i)) &&
            stats[i] + 1e-8 < problem.minimum[i]) catmod_furniture.shortfalls |= CM_BIT(catmod_furniture.index);
    return 1;
}

/* 回收和补位都只跑一轮。先让阁楼和右房消化余量，左侧培育房最后补位。 */
static void catmod_advance_room(void) {
    /* 箱子优先阁楼，最后才占核心种猫房的空位。 */
    static const unsigned fill_order[] = {CM_STRAY, CM_COMBAT, CM_MUTATION_ROOM, CM_WASH, CM_CORE};
    catmod_furniture.phase = 0;
    if (catmod_mode == CM_OPTIMIZE) {
        /* A 之后可能再给 B 补一次，补摆不重复计算房间数量。 */
        if (catmod_furniture.index == catmod_furniture.step) {
            ++catmod_furniture.applied;
            if (catmod_furniture.index == CM_WASH && catmod_furniture.refill_core) {
                catmod_furniture.index = CM_CORE;
                return;
            }
        }
    }
    if (++catmod_furniture.step == CATMOD_PROFILE_COUNT && catmod_mode != CM_TOP_UP) {
        ++catmod_mode;
        catmod_furniture.step = 0;
    }
    const unsigned step = catmod_furniture.step;
    catmod_furniture.index = catmod_mode == CM_TOP_UP && step < CATMOD_PROFILE_COUNT ? fill_order[step] : step;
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
        if (!catmod_furniture_verify(ui, &catmod_profiles[catmod_furniture.index])) {
            catmod_furniture_finish("五房整理已停止：房间摆放复查失败，请查看日志。");
            return;
        }
        if (catmod_furniture.cancel_after_verify) {
            catmod_furniture_finish("五房整理已取消，当前房间已复查，已完成的房间保留。");
            return;
        }
        catmod_advance_room();
    }
    if (catmod_furniture.index == CATMOD_PROFILE_COUNT) {
        double appeal;
        catmod_profile = NULL;
        const int shortfalls = catmod_furniture.shortfalls ||
            !catmod_house_appeal(NULL, &appeal) || appeal + 1e-8 < CATMOD_SKIP_STRAY_APPEAL;
        char message[180];
        const unsigned missing = catmod_furniture.missing_suppression;
        const int boxes = catmod_unused_boxes();
        char storage[48] = {0};
        if (boxes > 0) snprintf(storage, sizeof(storage), "；%d 个食物箱未放置", boxes);
        if (boxes < 0) snprintf(storage, sizeof(storage), "；食物箱库存未确认");
        snprintf(message, sizeof(message), "五房家具已整理%s%s%s。", storage,
            missing == CM_BIT(CM_COMBAT) ? "；C 房缺禁育，限单猫" :
            missing == CM_BIT(CM_MUTATION_ROOM) ? "；E 房缺禁育，限单猫" :
            missing ? "；C、E 房缺禁育，各限单猫" : "",
            shortfalls ? "；部分数值未达标" : "");
        catmod_furniture_finish(message);
        return;
    }
    const CatModFurnitureProfile* profile = &catmod_profiles[catmod_furniture.index];
    if (catmod_furniture.phase == 0) {
        double minimum[AF_STATS];
        const double maximum[AF_STATS] = {0};
        memcpy(minimum, profile->minima, sizeof(minimum));
        if (catmod_mode != CM_RELEASE && catmod_furniture.index == CM_COMBAT) {
            double appeal;
            catmod_profile = NULL;
            if (!catmod_house_appeal(CATMOD_COMBAT_ROOM, &appeal)) {
                catmod_furniture_finish("五房整理已停止：无法读取全屋吸引。");
                return;
            }
            minimum[CM_APPEAL] = fmax(0.0, CATMOD_SKIP_STRAY_APPEAL - appeal);
        }
        catmod_profile = profile;
        /* 原版在预览时读取功能家具开关。F8 临时打开，单间面板沿用玩家设置。 */
        const int previous_utilities = include_utilities;
        catmod_skip = 0;
        include_utilities = 1;
        preview(ui, profile->room, profile->selected, profile->targets, minimum, profile->caps, maximum);
        include_utilities = previous_utilities;
        if (catmod_skip) {
            catmod_advance_room();
            return;
        }
        if (plan_worker || plan_ready) {
            catmod_furniture.phase = 1;
            return;
        }
    } else if (plan_ready && af_within_caps(&problem, search.best.stats)) {
        if (catmod_mode == CM_TOP_UP && search.best.used == catmod_furniture.original_used) {
            plan_ready = 0;
            catmod_advance_room();
            return;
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
static int catmod_furniture_input(int type, void* event, int live) {
    if (type == 768 || type == 769) {
        const int key = integer(event, 0x18);
        int* down = key == 65 ? &catmod_f8_down : key == 41 ? &catmod_escape_down : NULL;
        if (type == 769 && down && *down) {
            *down = 0;
            return live;
        }
        if (type == 768 && down) {
            if (*down) return live;
            if (key == 65) *down = 1;
            if (!live) return 0;
            if (catmod_furniture.active) {
                *down = 1;
                // 已提交给游戏的布局必须等刷新后复查。取消只阻止下一间启动。
                if (catmod_furniture.phase == 2) {
                    catmod_furniture.cancel_after_verify = 1;
                } else {
                    catmod_furniture_finish("五房整理已取消，已完成的房间保留。");
                }
                return 1;
            }
            if (key == 65 && !ui_state.modal && !plan_worker && !refresh_pending) {
                memset(&catmod_furniture, 0, sizeof(catmod_furniture));
                if (!catmod_furniture_rooms()) {
                    catmod_furniture_finish("请确认五间房已解锁且房间属性可读取。");
                    return 1;
                }
                catmod_mode = CM_RELEASE;
                catmod_furniture.owner = ui_state.owner;
                catmod_furniture.scene = ui_state.scene;
                catmod_furniture.generation = ui_state.generation;
                catmod_furniture.tick = GetTickCount64();
                catmod_furniture.active = 1;
                return 1;
            }
        }
    }
    return live && catmod_furniture.active &&
        ((type >= 768 && type <= 771) || (type >= 1024 && type <= 1027));
}

/* 在原有家具 UI 上给出进度，家具模式退出后随场景一同隐藏。 */
static void catmod_furniture_status(double x, double y, double scale) {
    if (!catmod_furniture.active && GetTickCount64() >= catmod_furniture.status_until) {
        control_hide(&ui_state.catmod_status);
        return;
    }
    char message[180];
    if (catmod_furniture.cancel_after_verify && catmod_furniture.active) {
        snprintf(message, sizeof(message), "等待当前房间复查后停止");
    } else if (catmod_furniture.active) {
        const char* action = catmod_mode == CM_RELEASE ? "调配家具" :
            catmod_mode == CM_TOP_UP ? "补空位" : "整理家具";
        snprintf(message, sizeof(message), "%s %u／%u · Esc 取消",
            action, catmod_furniture.step, (unsigned)CATMOD_PROFILE_COUNT);
    } else {
        snprintf(message, sizeof(message), "%s", ui_status);
    }
    control_show(&ui_state.catmod_status, "AFCatModStatus", x + 60 * scale, y - 47 * scale, scale, 42);
    control_text(&ui_state.catmod_status, 0, "hint", message);
}
