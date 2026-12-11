#ifndef CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H
#define CATMOD_FIVE_ROOM_FURNITURE_PROFILE_H

#include "five_room_layout.h"

/* 同一套原生求解器使用五个数值轴。方案占用一个不用的统计轴检查禁育。 */
enum { CM_COMFORT, CM_STIMULATION, CM_HEALTH, CM_MUTATION, CM_APPEAL };
#define CM_BIT(stat) (1u << (stat))

/** 单间家具方案及数值门槛。 @author chenwenjia */
typedef struct {
    const char* room;
    unsigned selected, targets, caps;
    int suppression_axis, suppression_required, target_only;
    double minima[5];
} CatModFurnitureProfile;

/* 先满足两间繁殖房的门槛，再分配吸引、变异和野猫房的剩余家具。 */
static const CatModFurnitureProfile catmod_profiles[] = {
    {CATMOD_CORE_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, 1, {1, CATMOD_CORE_STIMULATION, 1, 0, 0}},
    {CATMOD_WASH_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, 1, {1, CATMOD_WASH_STIMULATION, 1, 0, 0}},
    {CATMOD_COMBAT_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL), 0,
     CM_MUTATION, 1, 1, {1, 0, 1, 1, CATMOD_SKIP_STRAY_APPEAL}},
    {CATMOD_MUTATION_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION) | CM_BIT(CM_APPEAL),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH) | CM_BIT(CM_APPEAL), 0,
     CM_APPEAL, 1, 0, {1, 0, 1, 0, 1}},
    {CATMOD_STRAY_ROOM, CM_BIT(CM_COMFORT) | CM_BIT(CM_STIMULATION) | CM_BIT(CM_HEALTH) | CM_BIT(CM_MUTATION),
     CM_BIT(CM_COMFORT) | CM_BIT(CM_HEALTH), CM_BIT(CM_MUTATION),
     CM_MUTATION, 0, 0, {1, 0, 1, 0, 0}},
};

enum { CATMOD_PROFILE_COUNT = sizeof(catmod_profiles) / sizeof(catmod_profiles[0]) };

#endif
