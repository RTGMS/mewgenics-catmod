"""用临时构建目录检查 ZIP 内容，不读取玩家目录。"""

from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_windows


class PackageTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.output = self.root / "CatMod.zip"
        self.furniture = self.root / "MewgenicsMods/mods/auto-furniture"
        for root, names in (
            (self.root / "AutoCattery", (
                "build/out/Release/AutoCattery.dll", "build/generated/auto_cattery_house.swf",
                "assets/description.json", "assets/swfs/swflist.gon.append",
                "assets/localization/strings.json", "assets/data/text/combined.csv.append",
                "THIRD_PARTY_NOTICES.md", "config/default_config.json", "config/user_config.json",
                "config/Protection.json")),
            (self.furniture, (
                "build/AutoFurniture.dll", "build/data-mod/description.json",
                "build/data-mod/swfs/auto_furniture.swf", "build/data-mod/swfs/swflist.gon.append",
                "LICENSE", "THIRD_PARTY_NOTICES.md")),
        ):
            for name in names:
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b"{}")

    def test_missing_ui(self):
        (self.furniture / "build/data-mod/swfs").rename(self.root / "absent")
        with self.assertRaisesRegex(ValueError, "auto_furniture.swf"):
            build_windows.package(self.root, self.output)
        self.assertFalse(self.output.exists())

    def test_empty_ui(self):
        (self.furniture / "build/data-mod/swfs/swflist.gon.append").write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "swflist.gon.append"):
            build_windows.package(self.root, self.output)
        self.assertFalse(self.output.exists())

    def test_no_player_config_or_duplicate_manifest(self):
        build_windows.package(self.root, self.output)
        with ZipFile(self.output) as archive:
            names = archive.namelist()
            self.assertEqual(len(names), len(set(names)))
            self.assertEqual([n for n in names if "/config/" in n],
                             ["Mewjector/mods/AutoCattery/config/default_config.json"])
            self.assertIn(b"CatMod", archive.read("Mewtator/mods/AutoFurniture/description.json"))
