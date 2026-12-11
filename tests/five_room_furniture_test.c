#include <assert.h>
#include <string.h>

#include "five_room_furniture_profile.h"
#include "solver.h"

/* 检查家具约束可被上游求解器接受，且不把禁育家具分给繁殖房。 */
int main(void) {
    assert(CATMOD_PROFILE_COUNT == 5);
    unsigned blocked = 0;
    for (unsigned i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        const CatModFurnitureProfile* profile = &catmod_profiles[i];
        for (unsigned j = 0; j < i; ++j)
            assert(strcmp(profile->room, catmod_profiles[j].room));
        const unsigned suppression = CM_BIT(profile->suppression_axis);
        AFProblem problem = {.width = 2, .height = 2, .selected = profile->selected,
            .targets = profile->targets, .caps = profile->caps, .target_only = profile->target_only};
        memcpy(problem.minimum, profile->minima, sizeof(profile->minima));
        assert(af_valid_problem(&problem));
        double with_statue[AF_STATS] = {0};
        with_statue[profile->suppression_axis] = 1;
        if (profile->suppression_required) {
            ++blocked;
            assert(profile->targets & suppression);
            assert(af_compare(&problem, with_statue, problem.base) > 0);
        } else {
            assert(profile->caps & suppression);
            assert(!af_within_caps(&problem, with_statue));
        }
    }
    assert(blocked == 2);
}
