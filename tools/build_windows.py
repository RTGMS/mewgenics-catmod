"""下载固定版本依赖、构建两个 Windows DLL，并打成自用安装包。"""

import argparse
import hashlib
import json
import os
from pathlib import Path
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


def assemble(options, sources_root):
    """编译原生 Mod 与匹配的界面资源，保留各自的加载目录。"""
    cattery = sources_root / "AutoCattery"
    cattery_build = cattery / "build"
    furniture = sources_root / "MewgenicsMods/mods/auto-furniture"
    subprocess.run([options.cmake, "-S", str(cattery), "-B", str(cattery_build),
                    "-G", "Visual Studio 17 2022", "-A", "x64",
                    "-DAUTOCATTERY_BUILD_TESTS=OFF", f"-DPython3_EXECUTABLE={sys.executable}"], check=True)
    subprocess.run([options.cmake, "--build", str(cattery_build), "--config", "Release",
                    "--target", "AutoCattery", "--parallel"], check=True)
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
        if file.name != "protection.json":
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

    for name, file in payload.items():
        if not file.is_file():
            raise ValueError(f"构建产物缺失：{name}")
    manifest = f"{data}/AutoFurniture/description.json"
    description = {"title": "Auto Furniture - CatMod", "author": "anitosq / chenwenjia",
                   "version": FURNITURE_VERSION, "description": "家具模式按 F8 整理五房。"}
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
    if not options.zig.is_file() or shutil.which(options.cmake) is None:
        parser.error("请提供有效的 Zig 和 CMake。")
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
