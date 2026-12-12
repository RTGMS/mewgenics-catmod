#ifndef CATMOD_FIVE_ROOM_LAYOUT_H
#define CATMOD_FIVE_ROOM_LAYOUT_H

/* 两个 DLL 共用报告的房间用途，防止家具和住猫的房号错位。 */
#define CATMOD_WASH_ROOM "Floor2_Large"
#define CATMOD_CORE_ROOM "Attic"
#define CATMOD_COMBAT_ROOM "Floor1_Large"
#define CATMOD_STRAY_ROOM "Floor1_Small"
#define CATMOD_MUTATION_ROOM "Floor2_Small"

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

/* 每只猫占用一点舒适度。两只种猫住进去后仍需大于零。 */
#define CATMOD_PAIR_OCCUPANCY 2

#endif
