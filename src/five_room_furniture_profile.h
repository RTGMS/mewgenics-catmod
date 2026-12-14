#ifndef CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H
#define CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H

#include "five_room_layout.h"
#include "solver.h"

/* 同一套原生求解器使用五个数值轴。方案占用一个不用的统计轴检查禁育。 */
enum { CM_COMFORT, CM_STIMULATION, CM_HEALTH, CM_MUTATION, CM_APPEAL };
#define CM_BIT(stat) (1u << (stat))

/* 用途和顺序共用索引，禁育不足时可直接指出房间。 */
enum { CM_CORE, CM_WASH, CM_COMBAT, CM_MUTATION_ROOM, CM_STRAY };

/** 单间家具方案及数值门槛。 @author chenwenjia */
typedef struct {
    const char* room;
    unsigned selected, targets, caps;
    int suppression_axis, prefer_suppression;
    double minima[AF_STATS];
} CatModFurnitureProfile;

/* 按 B、A、C、E、D 顺序传入原版单间面板的勾选项、Min 和 Max。 */
static const CatModFurnitureProfile catmod_profiles[] = {
    [CM_CORE] = {CATMOD_CORE_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, {CATMOD_BREEDING_COMFORT, CATMOD_CORE_STIMULATION, 1, 0, 0}},
    [CM_WASH] = {CATMOD_WASH_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, {CATMOD_BREEDING_COMFORT, CATMOD_WASH_STIMULATION, 1, 0, 0}},
    [CM_COMBAT] = {CATMOD_COMBAT_ROOM, CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL), CM_BIT(CM_MUTATION),
     CM_MUTATION, 1, {0, 0, 1, 1, CATMOD_SKIP_STRAY_APPEAL}},
    [CM_MUTATION_ROOM] = {CATMOD_MUTATION_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_APPEAL), CM_BIT(CM_APPEAL),
     CM_APPEAL, 1, {CATMOD_COMFORT_FLOOR, 0, 1, 0, 1}},
    /* 阁楼复用全屋吸引轴优化 FoodStorage，吸引总量仍按原版属性读取。 */
    [CM_STRAY] = {CATMOD_STRAY_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_APPEAL) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_APPEAL), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, {CATMOD_COMFORT_FLOOR, 0, 1, 0, 0}},
};

enum { CATMOD_PROFILE_COUNT = sizeof(catmod_profiles) / sizeof(catmod_profiles[0]) };

/* 先调出旧布局的可用家具，再优化，最后只补空位。 */
enum { CM_RELEASE, CM_OPTIMIZE, CM_TOP_UP };
/* 游戏的食物储存箱物品名，自动喂食器仍由原版固定。 */
#define CATMOD_FOOD_BOX "special_foodbox"

/* 阁楼尽量容纳所有食物箱，容量目标随实际可用库存变化。 */
static void catmod_storage_goal(AFProblem* layout) {
    double capacity = fmax(0, layout->base[CM_APPEAL]);
    for (int i = 0; i < layout->count; ++i)
        capacity += fmax(0, layout->shape[i].stats[CM_APPEAL]);
    layout->minimum[CM_APPEAL] = capacity;
}

/* 只从非培育房调出适合培育的家具，保留禁育、变异及其他家具需要的支撑。 */
static int catmod_release_items(const AFProblem* layout, AFSearch* result,
                                unsigned room, const unsigned char boxes[AF_ITEMS]) {
    unsigned char keep[AF_ITEMS] = {0};
    const CatModFurnitureProfile* profile = &catmod_profiles[room];
    double comfort = result->best.stats[CM_COMFORT], health = result->best.stats[CM_HEALTH];
    for (int i = 0; i < layout->count; ++i) {
        const double* stats = layout->shape[i].stats;
        const int useful = room >= CM_COMBAT && stats[profile->suppression_axis] == 0 &&
            (stats[CM_COMFORT] > 0 || stats[CM_STIMULATION] > 0) &&
            (room != CM_MUTATION_ROOM || stats[CM_MUTATION] <= 0) &&
            (room != CM_COMBAT || stats[CM_APPEAL] <= 0) &&
            (stats[CM_COMFORT] <= 0 || comfort - stats[CM_COMFORT] >= profile->minima[CM_COMFORT]) &&
            (stats[CM_HEALTH] <= 0 || health - stats[CM_HEALTH] >= profile->minima[CM_HEALTH]);
        keep[i] = boxes[i] ? room == CM_STRAY : !useful;
        if (!keep[i] && result->best.placement[i].used) {
            comfort -= stats[CM_COMFORT];
            health -= stats[CM_HEALTH];
        }
    }
    af_fix_dependencies(layout, &result->best, keep);
    const int used = result->best.used;
    for (int i = 0; i < layout->count; ++i)
        if (!keep[i]) result->best.placement[i].used = 0;
    if (!af_rebuild(layout, &result->best, result->grid, 0)) return -1;
    return result->best.used != used;
}

/* 只计算新增的占用格，挂点和支撑要求不计入面积。 */
static int catmod_coverage(const AFProblem* layout, const AFLayout* placed) {
    int cells = 0;
    for (int i = 0; i < layout->count; ++i)
        if (placed->placement[i].used) cells += layout->shape[i].solid;
    return cells;
}

/* 同一份优化结果多次调用原版补空位流程，保留占格多、同面积件数多的方案。 */
static void catmod_fill_gaps(const AFProblem* layout, AFSearch* result) {
    if (!af_within_caps(layout, result->best.stats)) return;
    const AFLayout base = result->best;
    af_fill_utilities(layout, result);
    AFLayout best = result->best;
    int coverage = catmod_coverage(layout, &best);
    /* 除库存原顺序外，试一次大件优先和最多十五次乱序。 */
    for (int pass = 0; pass < 16 && best.used < layout->count && !af_stopped(result); ++pass) {
        result->best = result->trial = base;
        if (!af_rebuild_checked(layout, &result->trial, result->grid, 0, result)) break;
        for (int i = 0; i < layout->count; ++i) {
            result->order[i] = i;
            const double area = pass == 0 ? layout->shape[i].solid : 0;
            result->priority[i] = area + (af_random(result) % 1000) / 1000.0;
        }
        if (!af_order(result, layout->count)) break;
        af_place(layout, result, 1);
        const int cells = catmod_coverage(layout, &result->best);
        if (cells > coverage || (cells == coverage && result->best.used > best.used)) {
            best = result->best;
            coverage = cells;
        }
    }
    result->best = best;
}

/* 首轮按两房现有舒适和闲置增益分配额度。首轮保留 B 房已有舒适，兼顾大件。 */
static int catmod_share_comfort(AFProblem* layout, const AFLayout* initial, double wash_comfort) {
    double current = layout->base[CM_COMFORT];
    double loose = 0, largest = 0;
    const double minimum = CATMOD_COMFORT_FLOOR;
    const int suppression = catmod_profiles[CM_CORE].suppression_axis;
    for (int i = 0; i < layout->count; ++i) {
        const AFShape* item = &layout->shape[i];
        const double comfort = item->stats[CM_COMFORT];
        if (initial->placement[i].used) {
            current += comfort;
        } else if (comfort > 0 && item->stats[suppression] <= 0) {
            loose += comfort;
            largest = fmax(largest, comfort);
        }
    }
    if (loose <= 0 || (current < minimum && current + loose + wash_comfort < minimum * 2)) return 0;
    const double share = ceil((current + loose + wash_comfort) / 2);
    double limit = fmax(fmax(minimum, current), share);
    /* 整件家具不能拆分，例如三件 +2 时，B 要能取到两件才能住一对。 */
    if (current < minimum) limit = fmax(limit, minimum + largest - 1);
    if (loose == largest && current <= wash_comfort) return 0;
    if (limit >= current + loose) return 0;
    layout->caps |= CM_BIT(CM_COMFORT);
    /* 原版要求 Max 严格大于 Min。仅首轮按可分得的份额下调目标。 */
    layout->minimum[CM_COMFORT] = fmin(layout->minimum[CM_COMFORT], limit);
    layout->maximum[CM_COMFORT] = limit + 1e-6;
    return 1;
}

/* 限制禁育叠加，给另一间留出雕像。上限容纳单件稀有家具和已固定的效果。 */
static void catmod_suppression_limit(AFProblem* layout, const CatModFurnitureProfile* profile) {
    if (!profile || !profile->prefer_suppression) return;
    const int axis = profile->suppression_axis;
    double limit = fmax(layout->minimum[axis] + 1e-6, layout->base[axis]);
    for (int i = 0; i < layout->count; ++i)
        limit = fmax(limit, layout->shape[i].stats[axis]);
    layout->maximum[axis] = limit;
}

#endif
