#ifndef CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H
#define CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H

#include "five_room_layout.h"

/* 同一套原生求解器使用五个数值轴。方案占用一个不用的统计轴检查禁育。 */
enum { CM_COMFORT, CM_STIMULATION, CM_HEALTH, CM_MUTATION, CM_APPEAL };
#define CM_BIT(stat) (1u << (stat))

/* 用途和顺序共用索引，禁育不足时可直接指出房间。 */
enum { CM_CORE, CM_WASH, CM_COMBAT, CM_MUTATION_ROOM, CM_STRAY };

/** 单间家具方案及数值门槛。 @author chenwenjia */
typedef struct {
    const char* room;
    unsigned selected, targets, caps, priority_targets, maximize;
    int suppression_axis, prefer_suppression;
    double minima[5];
} CatModFurnitureProfile;

/* 先照顾两间种猫房的健康和扣除住猫后的舒适度，再追求刺激。 */
static const CatModFurnitureProfile catmod_profiles[] = {
    [CM_CORE] = {CATMOD_CORE_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH), 0,
     CM_MUTATION, 0, {CATMOD_PAIR_OCCUPANCY + 1, CATMOD_CORE_STIMULATION, 1, 0, 0}},
    [CM_WASH] = {CATMOD_WASH_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH), 0,
     CM_MUTATION, 0, {CATMOD_PAIR_OCCUPANCY + 1, CATMOD_WASH_STIMULATION, 1, 0, 0}},
    [CM_COMBAT] = {CATMOD_COMBAT_ROOM, CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL), 0, CM_BIT(CM_HEALTH), 0,
     CM_MUTATION, 1, {0, 0, 1, 1, CATMOD_SKIP_STRAY_APPEAL}},
    [CM_MUTATION_ROOM] = {CATMOD_MUTATION_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_APPEAL), 0,
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_APPEAL, 1, {CATMOD_PAIR_OCCUPANCY + 1, 0, 1, 0, 1}},
    [CM_STRAY] = {CATMOD_STRAY_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION), 0, 0,
     CM_MUTATION, 0, {CATMOD_PAIR_OCCUPANCY + 1, 0, 1, 0, 0}},
};

enum { CATMOD_PROFILE_COUNT = sizeof(catmod_profiles) / sizeof(catmod_profiles[0]) };

#endif
