"""将 CatMod 扩展接到两个固定版本的上游源码副本。"""

import argparse
import json
from pathlib import Path
import re
import shutil


ROOT = Path(__file__).resolve().parents[1]
SUPPORTED_GAME_SHA256 = "4127cd6a792ae528bca6f65a8873dd61789591937d87656c2b586a5e30eb77ea"


def replace(path, before, after):
    """要求每个上游锚点只出现一次，防止在不同版本上误改。"""
    contents = path.read_text(encoding="utf-8")
    if contents.count(before) != 1:
        raise ValueError(f"上游文件与支持版本不一致：{path}，锚点 {before[:60]!r}")
    path.write_text(contents.replace(before, after, 1), encoding="utf-8")


def copy_overlays(destination, names):
    """复制本项目新增的实现文件。"""
    for name in names:
        shutil.copy2(ROOT / "src" / name, destination / name)


def prepare_native_build(root):
    """保持原有 SEH 过滤器，避免 Clang 捕获结构体返回值时崩溃。"""
    adapters = (
        ("mew_ui_house_move_invoke.c", "AcMewInvokeNativeHouseMove", "AcMewNativeHouseMoveResult",
         "house_cat, target_room"),
        ("mew_ui_house_detail_adapter.c", "AcMewOpenHouseCatDetails", "AcMewHouseDetailResult",
         "scene_manager, house_cat_component"),
    )
    for filename, method, result_type, arguments in adapters:
        path = root / "src/ui" / filename
        source = path.read_text(encoding="utf-8")
        declaration = f"{result_type} {method}("
        prefix, remainder = source.split(declaration, 1)
        parameters, body = remainder.split(") {", 1)
        if not body.rstrip().endswith("return result;\n}") or body.count(f"    {result_type} result;\n") != 1:
            raise ValueError(f"无法识别原生调用适配器：{filename}")
        body = body.replace(f"    {result_type} result;\n", "", 1)
        body = body.replace("memset(&result, 0, sizeof(result));", "memset(result, 0, sizeof(*result));", 1)
        body = re.sub(r"\bresult\.", "result->", body)
        body = body.replace("&result", "result").replace("return result;", "return;")
        wrapper = (f"\n{declaration}{parameters}) {{\n    {result_type} result;\n"
                   f"    {method}Impl({arguments}, &result);\n    return result;\n}}\n")
        path.write_text(prefix + "/* 在带 SEH 的函数内通过参数传递结果。 */\n" +
                        f"static void {method}Impl({parameters}, {result_type}* result) {{" +
                        body + wrapper, encoding="utf-8")

    for name in ("src/execution/backup_service.cpp", "src/save_safety/backup_manifest_store.cpp"):
        replace(root / name, "std::ofstream output(temporary, std::ios::binary | std::ios::trunc);",
                "std::ofstream output(std::filesystem::path{temporary}, std::ios::binary | std::ios::trunc);")


def prepare_cattery(root):
    """复用原生搬猫、清便和战斗推荐，替换五房配种规划。"""
    workflow = root / "src/workflow"
    copy_overlays(workflow, ("five_room_layout.h", "five_room_breeding.hpp"))
    preview = workflow / "preview_builder.cpp"
    contents = preview.read_text(encoding="utf-8")
    preview.write_text('#include "five_room_breeding.hpp"\n' + contents, encoding="utf-8")
    replace(preview, "          config_.room_planning.avoid_inbreeding_pairs,",
            "          capability != WorkflowCapability::MoveOnly &&\n"
            "              config_.room_planning.avoid_inbreeding_pairs,")
    replace(preview, "? room_planning::PlanCurrentBuildBalancedMoveOnlyRooms(\n"
            "                planning_input, config_.room_planning)",
            "? room_planning::five_rooms::PlanFiveRooms(\n"
            "                planning_input, breeding.value.ranked_pairs)")
    replace(preview, '\n  PreviewBundle bundle;',
            '\n  if (capability == WorkflowCapability::MoveOnly && !room_plan.validation_errors.empty()) {\n'
            '    state.Fail();\n'
            '    return {{}, ErrorCode::RoomDataUnavailable, room_plan.validation_errors.front()};\n'
            '  }\n\n  PreviewBundle bundle;')

    facade_header = root / "include/auto_cattery/workflow/organize_workflow_facade.hpp"
    replace(facade_header, "    [[nodiscard]] Result<void> ApplyConfig(Config config);",
            "    // 只有明确允许写入时，单击整理才自动提交内部预览。\n"
            "    [[nodiscard]] bool ApplyAfterPreview() const noexcept;\n"
            "    [[nodiscard]] Result<void> ApplyConfig(Config config);")
    facade = workflow / "organize_workflow_facade.cpp"
    replace(facade, "OrganizeWorkflowFacade::CurrentExecutionAvailability() const noexcept {\n"
            "    return capability_;\n}",
            "OrganizeWorkflowFacade::CurrentExecutionAvailability() const noexcept {\n"
            "    if (!config_.mod_enabled || config_.safe_mode || config_.force_read_only ||\n"
            "        config_.execution_safety.read_only_mode) return WorkflowCapability::PreviewOnly;\n"
            "    return capability_;\n}\n\n"
            "bool OrganizeWorkflowFacade::ApplyAfterPreview() const noexcept {\n"
            "    return config_.execution_safety.single_click_execute &&\n"
            "        CurrentExecutionAvailability() == WorkflowCapability::MoveOnly;\n}")
    replace(facade, "OrganizeWorkflowFacade::RequestExecutionOutcome() {\n",
            "OrganizeWorkflowFacade::RequestExecutionOutcome() {\n"
            "    if (CurrentExecutionAvailability() == WorkflowCapability::PreviewOnly) {\n"
            "        return {{}, ErrorCode::OperationCancelled, \"只读或安全模式下仅生成预览。\"};\n"
            "    }\n")
    button = root / "src/ui/house_button_controller.cpp"
    replace(button, "        if (awaiting_execution_) {\n            last_click_ = {};",
            "        if (awaiting_execution_ && workflow_.ApplyAfterPreview()) {\n"
            "            SetState(OrganizeButtonState::Running, preview.message);\n"
            "            continuation_execute_pending_ = true;\n"
            "            return;\n"
            "        }\n"
            "        if (awaiting_execution_) {\n            last_click_ = {};")
    replace(button, "constexpr auto kFailureHold = std::chrono::milliseconds(500);",
            "constexpr auto kFailureHold = std::chrono::milliseconds(2500);")
    bridge = root / "src/ui/mew_ui_bridge.cpp"
    replace(bridge, "    if (house_button_controller_) {\n        house_button_controller_->Poll();\n    }\n", "")
    replace(bridge, "    if (runtime_move_gateway_) {\n        const bool writable_house =\n"
            "            context.kind == UiContextKind::House &&\n"
            "            context.input_enabled &&\n"
            "            !context.save_in_progress &&\n"
            "            house_scene != scenes.end();\n"
            "        runtime_move_gateway_->SetHouseScene(",
            "    const bool writable_house =\n"
            "        observation.kind == UiContextKind::House &&\n"
            "        context.kind == UiContextKind::House && context.input_enabled &&\n"
            "        !context.save_in_progress && house_scene != scenes.end();\n"
            "    if (runtime_move_gateway_) {\n"
            "        runtime_move_gateway_->SetHouseScene(")
    replace(bridge, "    if (debug_probe_enabled_ && house_move_probe_controller_) {",
            "    // 先绑定本帧已验证的猫舍，再提交上一帧排队的一键搬猫。\n"
            "    if (house_button_controller_) {\n"
            "        if ((!writable_house ||\n"
            "             !house_button_controller_->IsAttachedToGeneration(context.scene_generation)) &&\n"
            "            house_button_controller_->IsAttached()) {\n"
            "            house_button_controller_->AbandonScene();\n"
            "        }\n"
            "        house_button_controller_->Poll();\n"
            "    }\n"
            "    if (debug_probe_enabled_ && house_move_probe_controller_) {")
    view = root / "src/ui/mew_ui_house_button_view.cpp"
    replace(view, '            : (english_ ? "Preview Unavailable" : "预览不可用");\n        enabled = false;',
            '            : (english_ ? "Preview Unavailable" : "预览不可用");\n'
            '        if (detail.find("缺少禁止繁殖") != std::string_view::npos) {\n'
            '            label = english_ ? "Needs anti-breeding furniture" : "缺少禁育家具";\n'
            '        } else if (detail.find("五房尚未解锁") != std::string_view::npos) {\n'
            '            label = english_ ? "Five rooms needed" : "需要五间房";\n'
            '        } else if (detail.find("no save snapshot matches") != std::string_view::npos) {\n'
            '            label = english_ ? "Save and retry" : "保存后重试";\n'
            '        }\n'
            '        enabled = false;')

    panel = root / "src/ui/in_game_panel_controller.cpp"
    content = panel.read_text(encoding="utf-8")
    if content.count("PollPopulationAutomation(context);") != 2:
        raise ValueError("无法识别 AutoCattery 的超额自动淘汰轮询")
    panel.write_text("\n".join(line for line in content.split("\n")
                               if "PollPopulationAutomation(context);" not in line), encoding="utf-8")

    # 两个 DLL 同时使用家具 Mod 的已知版本，更新游戏后停止原生写操作。
    gate = root / "src/save_safety/game_build_gate.cpp"
    replace(gate, "    // Do not hash or compare against a pinned build here. The native adapters\n"
            "    // perform pointer/signature checks at each call and report a safe failure\n"
            "    // when a future executable no longer matches their verified layout.\n"
            '    return {"mewgenics-compatible-executable"};',
            "    const auto hash = Sha256File(canonical);\n"
            f'    if (!hash || _stricmp(hash.value.c_str(), "{SUPPORTED_GAME_SHA256}") != 0) {{\n'
            "        return {{}, ErrorCode::UnsupportedGameBuild, \"五房版要求 Mewgenics 1.1.21239。\"};\n"
            "    }\n"
            '    return {"mewgenics-1.1.21239"};')

    config_file = root / "config/default_config.json"
    config = json.loads(config_file.read_text(encoding="utf-8"))
    config["general"]["safe_mode"] = False
    config["execution_safety"]["read_only_mode"] = False
    config["execution_safety"]["single_click_execute"] = True
    config["room_planning"]["offspring_all_seven_assist"] = False
    config_file.write_text(json.dumps(config, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    prepare_native_build(root)


def prepare_furniture(root):
    """扩展 Auto Furniture 的原生布局搜索和事务，添加五房批处理。"""
    mod = root / "mods/auto-furniture"
    copy_overlays(mod, ("five_room_layout.h", "five_room_furniture_profile.h", "five_room_furniture.h"))
    planner = mod / "planner.h"
    replace(planner, '#include "solver.h"', '#include "solver.h"\n'
            '#include "five_room_furniture_profile.h"\n'
            'static const CatModFurnitureProfile* catmod_profile;')
    replace(planner, 'static AFProblem problem;',
            '/* 批处理在当前房用闲置数值轴读取真实禁育效果。 */\n'
            'static const char* profile_stat_name(int index) {\n'
            '    return catmod_profile && catmod_profile->suppression_axis == index\n'
            '        ? "BreedSuppression" : stat_names[index];\n'
            '}\n'
            'static AFProblem problem;')
    replace(planner, 'strcmp(name,stat_names[j]))j++;', 'strcmp(name,profile_stat_name(j)))j++;')
    replace(planner, 'strcmp(name,stat_names[j]))stats[j]+=value;',
            'strcmp(name,profile_stat_name(j)))stats[j]+=value;')
    replace(planner, '    problem.caps=caps;if(maximum)',
            '    problem.target_only=catmod_profile && catmod_profile->target_only;\n'
            '    problem.caps=caps;if(maximum)')

    # 先满足数值门槛，再用最少件数，避免第一间把共享库存吃空。
    solver = mod / "solver.h"
    replace(solver, '    unsigned selected,targets,caps;', '    unsigned selected,targets,caps;\n    int target_only;')
    replace(solver, '    n=0;\n    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)){av[n]=a[i];bv[n++]=b[i];}',
            '    if(p->target_only)return 0;\n'
            '    n=0;\n    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)){av[n]=a[i];bv[n++]=b[i];}')

    ui = mod / "ui.h"
    assets = mod / "assets.py"
    replace(assets, "    root=Path(__file__).resolve().parent/'build/data-mod/swfs'",
            "    m.sprite('AFCatModStatus',m.paper(0,0,480,32)+"
            "[(m.field(4,4,472,24,16,align=2),'hint')])\n"
            "    root=Path(__file__).resolve().parent/'build/data-mod/swfs'")
    replace(ui, 'panel,pins,pin_rows[9],hint,shade,stats[AF_STATS]',
            'panel,pins,pin_rows[9],hint,catmod_status,shade,stats[AF_STATS]')
    replace(ui, 'static void ui_update(void* ui) {', '#include "five_room_furniture.h"\n\nstatic void ui_update(void* ui) {')
    replace(ui, '    if(!ui_live()) {\n        ui_state.text_ready=0;',
            '    if(!ui_live()) {\n'
            '        catmod_furniture_tick(ui);\n'
            '        catmod_furniture_key=0;\n        control_hide(&ui_state.catmod_status);\n'
            '        ui_state.text_ready=0;')
    replace(ui, '    ui_action(ui);\n    for(unsigned i=0;i<ui_state.count;i++) {',
            '    catmod_furniture_tick(ui);\n'
            '    if(!catmod_furniture.active)ui_action(ui);\n'
            '    for(unsigned i=0;i<ui_state.count;i++) {')
    replace(ui, '        control_hide(&ui_state.panel);control_hide(&ui_state.pins);\n        for(unsigned i=0;i<ui_state.count;i++) {',
            '        control_hide(&ui_state.panel);control_hide(&ui_state.pins);\n'
            '        catmod_furniture_status(x,y,s);\n'
            '        if(catmod_furniture.active)return;\n'
            '        for(unsigned i=0;i<ui_state.count;i++) {')
    replace(ui, '    int type=integer(event,0);',
            '    int type=integer(event,0);\n    if(catmod_furniture_input(type,event))return 0;')


def prepare(cattery, furniture, target):
    """隔离原始下载，任何失败都留在新建的构建目录内。"""
    if target.exists():
        raise ValueError(f"请选择新的构建目录：{target}")
    if not (cattery / "CMakeLists.txt").is_file() or not (furniture / "mods/auto-furniture/build.py").is_file():
        raise ValueError("需要两个上游源码包的根目录")
    target.mkdir(parents=True)
    excludes = shutil.ignore_patterns(".git", ".codex", ".auto-cattery", "build", "dist", "work", "__pycache__")
    cattery_output = target / "AutoCattery"
    furniture_output = target / "MewgenicsMods"
    shutil.copytree(cattery, cattery_output, ignore=excludes)
    shutil.copytree(furniture, furniture_output, ignore=excludes)
    prepare_cattery(cattery_output)
    prepare_furniture(furniture_output)


def main():
    """本地接入命令入口。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cattery-source", type=Path, required=True)
    parser.add_argument("--furniture-source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    prepare(options.cattery_source.resolve(), options.furniture_source.resolve(), options.output.resolve())
    print(f"五房版源码已备好：{options.output}")


if __name__ == "__main__":
    main()
