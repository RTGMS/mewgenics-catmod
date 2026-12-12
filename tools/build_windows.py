"""下载固定版本依赖、构建两个 Windows DLL，并打成自用安装包。"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from urllib.request import urlopen
from zipfile import ZIP_DEFLATED, ZipFile

from prepare_sources import FURNITURE_VERSION, ROOT, SUPPORTED_GAME_SHA256, prepare


# 使用正式版的完整依赖包和实测过锚点的家具源码提交。
CATTERY_ZIP = (
    "https://github.com/yun-666-666/Mewgenics-AutoCattery/releases/download/"
    "v0.5.35/AutoCattery-v0.5.35-source.zip",
    "f9e8fcfd283a4c6a1983aa13814398304c8463eaf5bd24e6a147b3e5e35955d7",
)
FURNITURE_TAR = (
    "https://codeload.github.com/anitosq/mewgenics-mods/tar.gz/5b28c8d14e71e340f0e6d705e09a1918fc470f2d",
    "fabc4e2735822df2316b40a890de859b24109334a70ab92f4e234c66b747df7d",
)
# 支持版本的校验数据来自 Auto Furniture 0.2.3 上游发行版。
FURNITURE_GAME_GUARD = ROOT / "tools/furniture_game_guard.json"


def digest(path):
    """以流式方式计算文件的 SHA-256。"""
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def download(source, result):
    """只使用字节内容与已核对副本一致的源码。"""
    url, expected = source
    with urlopen(url, timeout=60) as response, result.open("xb") as stream:
        shutil.copyfileobj(response, stream)
    if digest(result) != expected:
        raise ValueError(f"上游源码包校验失败：{result.name}")


def sources(root):
    """取回两个上游的根目录，禁止解包到临时目录之外。"""
    cattery = root / "cattery.zip"
    furniture = root / "furniture.tar.gz"
    download(CATTERY_ZIP, cattery)
    download(FURNITURE_TAR, furniture)
    with ZipFile(cattery) as archive:
        archive.extractall(root)
    with tarfile.open(furniture) as archive:
        archive.extractall(root, filter="data")
    return (root / "AutoCattery-v0.5.35-source",
            root / "mewgenics-mods-5b28c8d14e71e340f0e6d705e09a1918fc470f2d")


def build_cattery_with_zig(cattery, zig):
    """按固定版 AutoCattery 的目标清单构建 Windows x64 DLL 和界面。"""
    cmake = (cattery / "CMakeLists.txt").read_text(encoding="utf-8")
    target = re.search(r"add_library\(auto_cattery_core STATIC\s+([^)]*)\)", cmake)
    version = re.search(r"project\(AutoCattery VERSION ([\d.]+) ", cmake)
    if not target or not version:
        raise ValueError("无法识别 AutoCattery 的编译目标")
    files = target[1].split() + ["src/mod_main.cpp", "third_party/mew_ui_api/src/native/mew_ui_api.c"]
    options = [
        "-target", "x86_64-windows-gnu", "-O2", "-fms-extensions", "-DNDEBUG",
        "-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX", "-D_CRT_SECURE_NO_WARNINGS",
        f'-DAUTOCATTERY_VERSION="{version[1]}"',
        "-Iinclude", "-Isrc/ui", "-Ithird_party/json/include",
        "-Ithird_party/mewjector", "-Ithird_party/mew_ui_api/src/native",
    ]
    objects = Path("build/zig-objects")
    (cattery / objects).mkdir(parents=True, exist_ok=True)
    dll = Path("build/out/Release/AutoCattery.dll")
    (cattery / dll.parent).mkdir(parents=True, exist_ok=True)

    def compile_source(source):
        """对每个翻译单元使用对应的 Zig 驱动和同一套目标配置。"""
        obj = objects / f"{source.replace('/', '_')}.obj"
        driver = "cc" if source.endswith(".c") else "c++"
        standard = ["-std=c++20"] if driver == "c++" else []
        result = subprocess.run([str(zig), driver, *options, *standard, "-c", source, "-o", str(obj)],
                                cwd=cattery, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            raise RuntimeError(f"AutoCattery 编译失败 {source}\n{result.stdout.decode('utf-8', 'replace')}")
        return str(obj)

    with ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as pool:
        linked = list(pool.map(compile_source, files))
    subprocess.run([str(zig), "c++", "-target", "x86_64-windows-gnu", "-shared", *linked,
                    "-lbcrypt", "-luser32", "-lkernel32", "-o", str(dll)], cwd=cattery, check=True)
    subprocess.run([sys.executable, "-B", "tools/build_house_ui_asset.py",
                    "third_party/mew_ui_api/swfs/house_ui_test.swf", "build/generated/auto_cattery_house.swf"],
                   cwd=cattery, check=True)
    print(f"AutoCattery DLL 已构建，编译单元 {len(linked)}")


def build_cattery_with_cmake(cattery, cmake):
    """保留本地原有的 Visual Studio 编译入口。"""
    cattery_build = cattery / "build"
    subprocess.run([cmake, "-S", str(cattery), "-B", str(cattery_build),
                    "-G", "Visual Studio 17 2022", "-A", "x64",
                    "-DAUTOCATTERY_BUILD_TESTS=OFF", f"-DPython3_EXECUTABLE={sys.executable}"], check=True)
    subprocess.run([cmake, "--build", str(cattery_build), "--config", "Release",
                    "--target", "AutoCattery", "--parallel"], check=True)


def test_native(sources_root, zig):
    """在与发布版一致的上游代码上执行策略、求解器和取消流程测试。"""
    cattery = sources_root / "AutoCattery"
    furniture = sources_root / "MewgenicsMods/mods/auto-furniture"
    tests = ROOT / "tests"
    with tempfile.TemporaryDirectory(prefix="catmod-tests-") as directory:
        for name in ("five_room_furniture_test", "five_room_furniture_flow_test"):
            exe = Path(directory) / f"{name}.exe"
            subprocess.run([zig, "cc", "-O1", "-UNDEBUG", "-I", furniture,
                            tests / f"{name}.c", "-o", exe], check=True)
            subprocess.run([exe], check=True)
        exe = Path(directory) / "five_room_policy_test.exe"
        subprocess.run([zig, "c++", "-std=c++20", "-O1", "-UNDEBUG",
                        "-I", cattery / "include", "-I", cattery / "src/workflow",
                        tests / "five_room_policy_test.cpp", cattery / "src/snapshot/domain.cpp",
                        cattery / "src/room_planning/validator.cpp", cattery / "src/protection/policy.cpp",
                        "-o", exe], check=True)
        subprocess.run([exe], check=True)
    print("五房策略、家具求解和家具流程测试通过")


def assemble(options, sources_root):
    """编译原生 Mod 与匹配的界面资源，保留各自的加载目录。"""
    cattery = sources_root / "AutoCattery"
    furniture = sources_root / "MewgenicsMods/mods/auto-furniture"
    test_native(sources_root, options.zig)
    if options.zig_cattery:
        build_cattery_with_zig(cattery, options.zig)
    else:
        build_cattery_with_cmake(cattery, options.cmake)
    guard_args = (["--exe", str(options.game)] if options.game else
                  ["--guard", str(FURNITURE_GAME_GUARD)])
    subprocess.run([sys.executable, "-B", str(furniture / "build.py"),
                    *guard_args, "--zig", str(options.zig)], check=True)
    package(sources_root, options.output)


def package(sources_root, output):
    """验证并打包两个已编译的 DLL 及对应的数据目录。"""
    cattery = sources_root / "AutoCattery"
    cattery_build = cattery / "build"
    furniture = sources_root / "MewgenicsMods/mods/auto-furniture"
    runtime = "Mewjector/mods"
    data = "Mewtator/mods"
    payload = {
        f"{runtime}/AutoCattery.dll": cattery_build / "out/Release/AutoCattery.dll",
        f"{data}/AutoCattery/swfs/auto_cattery_house.swf": cattery_build / "generated/auto_cattery_house.swf",
        f"{data}/AutoCattery/description.json": cattery / "assets/description.json",
        f"{data}/AutoFurniture/AutoFurniture.dll": furniture / "build/AutoFurniture.dll",
        "README.md": ROOT / "README.md",
        "licenses/AutoFurniture-LICENSE.txt": furniture / "LICENSE",
        "licenses/AutoFurniture-THIRD_PARTY_NOTICES.md": furniture / "THIRD_PARTY_NOTICES.md",
        "licenses/AutoCattery-THIRD_PARTY_NOTICES.md": cattery / "THIRD_PARTY_NOTICES.md",
    }
    for file in (cattery / "config").glob("*.json"):
        if file.name.casefold() not in {"protection.json", "user_config.json"}:
            payload[f"{runtime}/AutoCattery/config/{file.name}"] = file
    for name in ("localization", "data/text", "swfs"):
        for file in (cattery / "assets" / name).iterdir():
            if file.is_file():
                target = runtime if name == "localization" else data
                payload.setdefault(f"{target}/AutoCattery/{name}/{file.name}", file)
    for file in (furniture / "build/data-mod").rglob("*"):
        if file.is_file():
            relative = file.relative_to(furniture / "build/data-mod").as_posix()
            payload[f"{data}/AutoFurniture/{relative}"] = file

    # 不能仅检查遍历到的文件，整个目录缺失时 rglob 会返回空集合。
    required = (
        f"{runtime}/AutoCattery/config/default_config.json",
        f"{runtime}/AutoCattery/localization/strings.json",
        f"{data}/AutoCattery/swfs/swflist.gon.append",
        f"{data}/AutoFurniture/swfs/auto_furniture.swf",
        f"{data}/AutoFurniture/swfs/swflist.gon.append",
    )
    for name in required:
        if name not in payload:
            raise ValueError(f"构建产物缺失：{name}")
    for name, file in payload.items():
        if not file.is_file() or file.stat().st_size == 0:
            raise ValueError(f"构建产物缺失：{name}")
    manifest = f"{data}/AutoFurniture/description.json"
    description = {"title": "Auto Furniture - CatMod", "author": "anitosq / chenwenjia",
                   "version": FURNITURE_VERSION, "description": "家具模式按 F8 整理五房。"}
    # 安装元数据由本项目生成，避免上游同名文件形成重复 ZIP 条目。
    payload.pop(manifest, None)
    names = sorted([*payload, manifest])
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "x", compression=ZIP_DEFLATED) as archive:
        for name in names:
            if name == manifest:
                archive.writestr(name, json.dumps(description, ensure_ascii=False, indent=2) + "\n")
            else:
                archive.write(payload[name], name)
    with ZipFile(output) as archive:
        if archive.testzip() or archive.namelist() != names:
            raise ValueError("安装包内容校验失败")
    print(f"CatMod Windows 测试包：{output}")


def main():
    """使用 Windows 原生工具构建，可选用游戏执行文件重新校验版本。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, help="Mewgenics.exe 的完整路径，省略时使用固定版本校验数据")
    parser.add_argument("--zig", type=Path, required=True, help="Zig 0.15.2 的 zig.exe")
    parser.add_argument("--zig-cattery", action="store_true", help="同时使用 Zig 编译 AutoCattery")
    parser.add_argument("--cmake", default="cmake", help="CMake 3.25+ 的命令或路径")
    parser.add_argument("--output", type=Path, default=ROOT / "dist/CatMod-Windows-x64-beta.zip")
    parser.add_argument("--prepared", type=Path, help="已运行 prepare_sources.py 的目录")
    options = parser.parse_args()
    if os.name != "nt":
        parser.error("此构建需要 Windows x64 和 Visual Studio 2022。")
    options.zig = options.zig.resolve()
    options.output = options.output.resolve()
    if options.game:
        options.game = options.game.resolve()
        if not options.game.is_file() or digest(options.game) != SUPPORTED_GAME_SHA256:
            parser.error("只接受已核对的 Mewgenics 1.1.21239（Steam build 25143593）。")
    if not options.zig.is_file():
        parser.error("请提供有效的 Zig。")
    if not options.zig_cattery and shutil.which(options.cmake) is None:
        parser.error("请提供有效的 CMake，或使用 --zig-cattery。")
    if options.output.exists():
        parser.error("请提供一个尚不存在的 ZIP 输出路径。")
    if options.prepared:
        assemble(options, options.prepared.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="catmod-") as directory:
            temporary = Path(directory)
            target = temporary / "integrated"
            prepare(*sources(temporary), target)
            assemble(options, target)


if __name__ == "__main__":
    main()
