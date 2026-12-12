#include <assert.h>
#include <string.h>

#include "five_room_furniture_profile.h"
#include "solver.h"

/* 用一个家具格制造库存取舍，验证软目标之间的顺序。 */
static void test_scarce_stock(unsigned index, const double first[AF_STATS], const double second[AF_STATS]) {
    static AFProblem problem;
    const CatModFurnitureProfile* profile = &catmod_profiles[index];
    memset(&problem, 0, sizeof(problem));
    problem.width = problem.height = 1;
    problem.count = 2;
    problem.selected = profile->selected;
    problem.targets = profile->targets;
    problem.caps = profile->caps;
    problem.priority_targets = profile->priority_targets;
    problem.maximize = profile->maximize;
    problem.suppression_target = profile->prefer_suppression ? profile->suppression_axis + 1 : 0;
    problem.target_only = 1;
    memcpy(problem.minimum, profile->minima, sizeof(problem.minimum));
    for (unsigned i = 0; i < 2; ++i) {
        problem.shape[i].cells[0] = (AFCell){0, 0, 1};
        problem.shape[i].count = problem.shape[i].solid = 1;
        memcpy(problem.shape[i].stats, i == 0 ? first : second, sizeof(problem.shape[i].stats));
    }
    AFLayout initial = {0};
    AFSearch search = {0};
    assert(af_compare(&problem, first, second) > 0);
    assert(af_start(&problem, &search, &initial));
    for (int i = 0; i < 64; ++i) af_step(&problem, &search);
    assert(search.best.used == 1 && search.best.placement[0].used);
}

/* 检查家具约束可被上游求解器接受，且不把禁育家具分给繁殖房。 */
int main(void) {
    assert(CATMOD_PROFILE_COUNT == 5);
    unsigned blocked = 0;
    for (unsigned i = 0; i < CATMOD_PROFILE_COUNT; ++i) {
        const CatModFurnitureProfile* profile = &catmod_profiles[i];
        for (unsigned j = 0; j < i; ++j)
            assert(strcmp(profile->room, catmod_profiles[j].room));
        const unsigned suppression = CM_BIT(profile->suppression_axis);
        static AFProblem problem;
        memset(&problem, 0, sizeof(problem));
        problem.width = problem.height = 2;
        problem.selected = profile->selected;
        problem.targets = profile->targets;
        problem.caps = profile->caps;
        problem.target_only = 1;
        memcpy(problem.minimum, profile->minima, sizeof(profile->minima));
        assert(af_valid_problem(&problem));
        double with_statue[AF_STATS] = {0};
        with_statue[profile->suppression_axis] = 1;
        if (profile->prefer_suppression) {
            ++blocked;
            assert(profile->targets & suppression);
            assert(af_compare(&problem, with_statue, problem.base) > 0);
        } else {
            assert(profile->caps & suppression);
            assert(!af_within_caps(&problem, with_statue));
        }
    }
    assert(blocked == 2);
    const double comfort_and_health[] = {3, 5, 1, 0, 0};
    const double high_stimulation[] = {0, 32, 0, 0, 0};
    test_scarce_stock(CM_CORE, comfort_and_health, high_stimulation);
    test_scarce_stock(CM_WASH, comfort_and_health, high_stimulation);
    const double statue[] = {0, 0, 0, 1, 0};
    const double appeal[] = {0, 0, 1, 0, 75};
    test_scarce_stock(CM_COMBAT, statue, appeal);
    const double more_mutation[] = {3, 0, 1, 8, 0};
    const double more_comfort[] = {12, 0, 2, 2, 0};
    test_scarce_stock(CM_MUTATION_ROOM, more_mutation, more_comfort);
}
