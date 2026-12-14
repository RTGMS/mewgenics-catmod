"""将 CatMod 扩展接到两个固定版本的上游源码副本。"""

import argparse
import json
from pathlib import Path
import re
import shutil


ROOT = Path(__file__).resolve().parents[1]
SUPPORTED_GAME_SHA256 = "4127cd6a792ae528bca6f65a8873dd61789591937d87656c2b586a5e30eb77ea"
# 家具 DLL 与安装元数据对外显示相同的 CatMod 版本。
FURNITURE_VERSION = "0.2.3-catmod-beta"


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
    # 与 Auto Furniture 的左右标签一致，二楼 Large 在右侧。
    labels = root / "src/ui/in_game_preview_model.cpp"
    for old, new in (('1F Large" : "一楼大房', '1F Left" : "一楼左房'),
                     ('1F Small" : "一楼小房', '1F Right" : "一楼右房'),
                     ('2F Small" : "二楼小房', '2F Left" : "二楼左房'),
                     ('2F Large" : "二楼大房', '2F Right" : "二楼右房')):
        replace(labels, old, new)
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

    # 同猫数的其他存档可能有完全不同的房间家具和族谱。
    adapter = root / "src/ui/runtime_matched_save_snapshot_adapter.cpp"
    replace(adapter, '#include <sstream>', '#include <sstream>\n#include <unordered_set>')
    replace(adapter,
            '    const auto selected = std::ranges::find_if(\n'
            '        candidates.value,\n'
            '        [expected_cats](const auto& candidate) {\n'
            '            return candidate.cats.size() == expected_cats;\n'
            '        });',
            '    std::unordered_set<snapshot::CatId> runtime_ids;\n'
            '    if (runtime_state) {\n'
            '        for (const auto& cat : runtime_state->cats) runtime_ids.insert(cat.cat_id);\n'
            '    }\n'
            '    const auto matches = [&](const auto& candidate) {\n'
            '        if (candidate.cats.size() != expected_cats) return false;\n'
            '        if (!runtime_state) return true;\n'
            '        auto remaining = runtime_ids;\n'
            '        return remaining.size() == expected_cats && std::ranges::all_of(\n'
            '            candidate.cats, [&](const auto& cat) { return remaining.erase(cat.id) == 1; });\n'
            '    };\n'
            '    const auto selected = std::ranges::find_if(candidates.value, matches);\n'
            '    if (runtime_state && selected != candidates.value.end() &&\n'
            '        std::find_if(std::next(selected), candidates.value.end(), matches) != candidates.value.end()) {\n'
            '        return {{}, ErrorCode::CatDataUnavailable, "多份存档的猫 ID 相同，无法确定当前存档。"};\n'
            '    }')
    replace(adapter, 'no save snapshot matches the current House cat count',
            'no save snapshot matches the current House cats')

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
            '        } else if (detail.find("多份存档的猫 ID 相同") != std::string_view::npos) {\n'
            '            label = english_ ? "Multiple matching saves" : "存档无法区分";\n'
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


def prepare_furniture_build(build):
    """允许 CI 读取锁定的游戏校验数据，继续复用上游构建和资源校验。"""
    replace(build, "import hashlib\n", "import hashlib\nimport json\n")
    replace(build, "def main():\n",
            'def game_guards(args):\n'
            '    """从游戏或已核对的版本记录取得相同的运行时校验数据。"""\n'
            '    if args.exe:\n'
            '        data = args.exe.read_bytes()\n'
            '        if hashlib.sha256(data).hexdigest() != EXPECTED:\n'
            '            raise SystemExit("Unsupported executable. No DLL built.")\n'
            '        return {"UPDATE_BYTES": rva_bytes(data, 0x1A5AB0),\n'
            '                "INPUT_BYTES": rva_bytes(data, 0xC36110),\n'
            '                "HIT_BYTES": rva_bytes(data, 0x97F0E0),\n'
            '                "HOVER_BYTES": rva_bytes(data, 0x1A0880)}\n'
            '    guard = json.loads(args.guard.read_text(encoding="ascii"))\n'
            '    expected_names = ("UPDATE_BYTES", "INPUT_BYTES", "HIT_BYTES", "HOVER_BYTES")\n'
            '    if guard["game_sha256"] != EXPECTED or set(guard["prologue_bytes"]) != set(expected_names):\n'
            '        raise SystemExit("游戏校验数据与支持版本不一致。")\n'
            '    checks = {name: bytes.fromhex(guard["prologue_bytes"][name]) for name in expected_names}\n'
            '    if any(len(value) != 64 for value in checks.values()):\n'
            '        raise SystemExit("游戏校验数据长度错误。")\n'
            '    return checks\n'
            '\n\n'
            'def main():\n')
    replace(build, '    parser.add_argument("--exe", type=Path, required=True)',
            '    source = parser.add_mutually_exclusive_group(required=True)\n'
            '    source.add_argument("--exe", type=Path)\n'
            '    source.add_argument("--guard", type=Path)')
    replace(build, '    data = args.exe.read_bytes()\n'
            '    if hashlib.sha256(data).hexdigest() != EXPECTED:\n'
            '        raise SystemExit("Unsupported executable. No DLL built.")',
            '    checks = game_guards(args)')
    replace(build, ',\n              "UPDATE_BYTES": rva_bytes(data, 0x1A5AB0),\n'
            '              "INPUT_BYTES": rva_bytes(data, 0xC36110),\n'
            '              "HIT_BYTES": rva_bytes(data, 0x97F0E0),\n'
            '              "HOVER_BYTES": rva_bytes(data, 0x1A0880)}',
            ',\n              **checks}')


def prepare_furniture(root):
    """接入五房属性和批处理界面，原版求解器负责选件、搜索和摆放。"""
    mod = root / "mods/auto-furniture"
    copy_overlays(mod, ("five_room_layout.h", "five_room_furniture_profile.h", "five_room_furniture.h"))
    prepare_furniture_build(mod / "build.py")
    (mod / "VERSION").write_text(f"{FURNITURE_VERSION}\n", encoding="ascii")
    planner = mod / "planner.h"
    replace(planner, '#include "solver.h"', '#include "solver.h"\n'
            '#include "five_room_furniture_profile.h"\n'
            'static const CatModFurnitureProfile* catmod_profile;\n'
            '/* 搜索线程只读取启动时记录的批处理阶段。 */\n'
            'static int catmod_mode, catmod_worker_mode, catmod_skip;\n'
            'static void catmod_room_settings(AFProblem* layout, const AFLayout* initial);')
    replace(planner, 'static AFProblem problem;',
            '/* 批处理在当前房用闲置数值轴读取真实禁育效果。 */\n'
            'static const char* profile_stat_name(int index) {\n'
            '    if (catmod_profile == &catmod_profiles[CM_STRAY] && index == CM_APPEAL) return "FoodStorage";\n'
            '    return catmod_profile && catmod_profile->suppression_axis == index\n'
            '        ? "BreedSuppression" : stat_names[index];\n'
            '}\n'
            'static AFProblem problem;')
    replace(planner, 'strcmp(name,stat_names[j]))j++;', 'strcmp(name,profile_stat_name(j)))j++;')
    replace(planner, 'strcmp(name,stat_names[j]))stats[j]+=value;',
            'strcmp(name,profile_stat_name(j)))stats[j]+=value;')
    replace(planner, '        if(!metadata(item,&shape,&utility)||!read_shape(item,&shape,asset)) {',
            '        if(!metadata(item,&shape,&utility)||!read_shape(item,&shape,asset)) {\n'
            '            if(catmod_profile && !here)continue; /* 无法建模的闲置家具原地保留。 */')
    # F8 让原版补空位流程也尝试普通家具。排除数值轴被禁育替代的家具，防止盲填变异。
    replace(planner, '    *utility=0;int effects=0;', '    *utility=catmod_profile!=NULL;int effects=0;')
    replace(planner, '        else if(value!=0)*utility=1;',
            '        else if(value!=0 && !catmod_profile)*utility=1;\n'
            '        else if(value!=0 && !strcmp(name,stat_names[catmod_profile->suppression_axis]))*utility=0;')

    # 五房模式下留出食物箱，阁楼摆完后再开放给其他房间。
    replace(planner, '        if(!here&&item->room[0])continue;',
            '        if(!here&&item->room[0])continue;\n'
            '        if(catmod_profile && !here && (catmod_mode == CM_RELEASE ||\n'
            '            (catmod_mode == CM_OPTIMIZE && catmod_profile != &catmod_profiles[CM_STRAY] &&\n'
            '             !strcmp(item->name, CATMOD_FOOD_BOX)))) continue;')
    replace(planner, '    InterlockedExchange(&plan_cancel,0);',
            '    if(catmod_profile && catmod_mode == CM_RELEASE) {\n'
            '        unsigned char boxes[AF_ITEMS] = {0};\n'
            '        for(int i=0;i<problem.count;++i)\n'
            '            boxes[i] = !strcmp(plan_items[plan_indices[i]].name,CATMOD_FOOD_BOX);\n'
            '        search.best = initial;\n'
            '        int changed = catmod_release_items(&problem,&search,(unsigned)(catmod_profile-catmod_profiles),boxes);\n'
            '        catmod_skip = changed == 0; plan_ready = changed > 0; return;\n'
            '    }\n'
            '    catmod_worker_mode = catmod_profile ? catmod_mode : -1;\n'
            '    if(catmod_worker_mode == CM_TOP_UP && (initial.used != search.best.used ||\n'
            '        initial.used == problem.count)) { catmod_skip=1; return; }\n'
            '    InterlockedExchange(&plan_cancel,0);')
    replace(planner, '    while(search.iterations<3000&&!af_stopped(&search))af_step(&problem,&search);',
            '    if(catmod_worker_mode != CM_TOP_UP)\n'
            '        while(search.iterations<3000&&!af_stopped(&search))af_step(&problem,&search);')
    replace(planner, '    if(!af_stopped(&search))af_fill_utilities(&problem,&search);',
            '    if(catmod_worker_mode >= 0) catmod_fill_gaps(&problem,&search);\n'
            '    else if(!af_stopped(&search))af_fill_utilities(&problem,&search);')
    replace(planner, '    if(!af_valid_problem(&problem)||!af_rebuild(&problem,&initial,search.grid,0)) {',
            '    catmod_room_settings(&problem, &initial);\n'
            '    if(!af_valid_problem(&problem)||!af_rebuild(&problem,&initial,search.grid,0)) {')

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
            '        control_hide(&ui_state.catmod_status);\n'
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
    replace(ui, '    if(!ui_live())return original_input(input,event);\n    int type=integer(event,0);',
            '    const int live=ui_live();\n    int type=integer(event,0);\n'
            '    if(catmod_furniture_input(type,event,live))return 0;\n'
            '    if(!live)return original_input(input,event);')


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
