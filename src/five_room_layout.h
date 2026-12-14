#ifndef CATMOD_FIVE_ROOM_LAYOUT_H
#define CATMOD_FIVE_ROOM_LAYOUT_H

/* 两个 DLL 共用 Auto Furniture 的左右映射。二楼的 Small 在左侧。 */
#define CATMOD_CORE_ROOM "Floor1_Large"
#define CATMOD_WASH_ROOM "Floor2_Small"
#define CATMOD_COMBAT_ROOM "Floor1_Small"
#define CATMOD_MUTATION_ROOM "Floor2_Large"
#define CATMOD_STRAY_ROOM "Attic"

/* 报告第 7、8 节的培养目标。种子期和过渡配对使用独立上限。 */
#define CATMOD_CORE_STIMULATION 32.0
#define CATMOD_WASH_STIMULATION 25.0
#define CATMOD_SKIP_STRAY_APPEAL 75.0
#define CATMOD_STABLE_COI 0.20
#define CATMOD_TRANSITION_COI 0.4375
#define CATMOD_WASH_TARGET 0.15
/* 快照仅提供年龄。按报告约 25 天寿命预留至少 5 天接班时间。 */
#define CATMOD_SUCCESSION_AGE 20
#define CATMOD_BREED_SUPPRESSION 0.99

/* 每间配种房仅安排一对，前四只猫不触发拥挤扣减。 */
#define CATMOD_PAIR_OCCUPANCY 2
/* 家具紧缺时，安排配对仍保留的最低舒适度。 */
#define CATMOD_COMFORT_FLOOR 3.0
/* A、B 房的家具优化目标，达到后仍继续提升舒适度。 */
#define CATMOD_BREEDING_COMFORT 10.0

#endif
