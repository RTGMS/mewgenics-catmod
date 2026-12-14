# CatMod 五房猫舍

面向已经解锁五间房的 Mewgenics 存档。家具模式按 **F8**，按五房用途从已有库存和各房已有家具算布局。退出家具模式并正常保存后，点击猫舍的 **自动整理猫舍**，按族谱和基础属性分猫并清便。完成后由玩家点游戏的「过夜」。战斗推荐沿用 AutoCattery 的「次日战斗猫推荐」按钮，可从推荐结果打开猫详情。

## 安装（可交给 AI 执行）

`CatMod-Windows-x64-beta.zip` 是成品包，已包含修改版 `AutoCattery`、`AutoFurniture` 及配套界面文件。额外依赖是 **Mewjector API 3+** 和 **Mewtator**。适用游戏版本为 **Windows x64 的 Mewgenics 1.1.21239（Steam build 25143593）**。游戏安装和 Mod 目录以这台机器的实际设置为准。

推送 Git tag 后，GitHub 会为该 tag 对应的提交打包。在 **Actions → Windows 安装包** 打开对应 tag 的成功运行，在 **Artifacts** 下载 `CatMod-Windows-x64-beta.zip`。 [GitHub Actions 打包页](https://github.com/RTGMS/mewgenics-catmod/actions/workflows/build-windows.yml)

### 1. 确认游戏版本和目录

1. 完全退出 Mewgenics。通过 Steam 库的「管理 → 浏览本地文件」找到 `Mewgenics.exe`，把它所在的目录记为 `<游戏目录>`。
2. 可用 PowerShell 的 `Get-FileHash -Algorithm SHA256 -LiteralPath '<游戏目录>\Mewgenics.exe'` 核对版本，调用前替换占位路径。支持的 SHA-256 是 `4127cd6a792ae528bca6f65a8873dd61789591937d87656c2b586a5e30eb77ea`。如果校验不同，记录实际游戏版本和 Steam 分支，先解决兼容性再安装。
3. 确认 Mewjector 的 `version.dll` 与 `Mewgenics.exe` 同级。若缺少前置，从其正式发行渠道安装。打开 Mewtator，确认它指向同一个游戏目录，并记下它当前使用的 **Mod 存放目录**，下文写作 `<Mewtator Mod 目录>`。 [Mewjector 安装说明](https://github.com/githubuser508/mewjector#quick-start) · [Mewtator DLL 支持说明](https://github.com/dancomstock/mewtator#dll-mod-support)

### 2. 解压并复制文件

先把 ZIP 解压到临时目录。这个 ZIP 有两套目标路径，按表复制各项。更新前备份要替换的同名文件，并保留已有的 `user_config.json` 和 `protection.json`。

| ZIP 内的来源 | 实际安装位置 |
|---|---|
| `Mewjector/mods/AutoCattery.dll` | `<游戏目录>\mods\AutoCattery.dll` |
| `Mewjector/mods/AutoCattery/` 的内容 | `<游戏目录>\mods\AutoCattery\`，合并 `config` 与 `localization` |
| `Mewtator/mods/AutoCattery/` | `<Mewtator Mod 目录>\AutoCattery\`，应直接包含 `description.json` 和 `swfs` |
| `Mewtator/mods/AutoFurniture/` | `<Mewtator Mod 目录>\AutoFurniture\`，应直接包含 `AutoFurniture.dll`、`description.json` 和 `swfs` |

检查 Mewjector 扫描位置及 Mewtator 启用的目录。旧同名 DLL 如果位于另一加载位置，先移到扫描范围外的备份目录。特别是 `<游戏目录>\mods\AutoFurniture.dll` 里的旧版可能会比 Mewtator 目录里新版更早被载入。安装后的两个组件仍以 `AutoCattery` 和 `AutoFurniture` 为目录名，CatMod ZIP 已经提供这两个组件。

### 3. 从 Mewtator 启用并验证

1. 在 Mewtator 刷新 Mod 列表，启用 `AutoCattery` 和 `AutoFurniture`。到 **设置 → 启动选项**开启 **DLL Mod Support**，从 Mewtator 启动游戏。
2. 打开 `<游戏目录>\mod_logs\chainloader.log`，核对 `AutoCattery.dll` 来自游戏的 `mods`，`AutoFurniture.dll` 来自 Mewtator 的 `AutoFurniture` 目录。若没有该日志，先检查 `version.dll` 的位置和 Mewtator 启动方式。若有 `Inactive`，按后面的具体原因核对游戏版本、界面文件和是否加载了旧 DLL。
3. 在普通猫舍按 **F10**，检查 AutoCattery 面板。进入家具模式后，检查房间是否出现魔杖图标。要进一步实测，使用备份的五房存档，按 **F8** 测试家具整理，再退出家具模式、正常保存，测试 **「自动整理猫舍」** 是否搬猫并清便。安装验证可以停在这里，由玩家决定是否过夜。

若按钮可见但只生成预览，旧的用户配置可能覆盖安装包默认值。想恢复单击执行时，在 F10 关闭「只读模式」并开启「单击执行模式」，同时确认 `<游戏目录>\mods\AutoCattery\config\user_config.json` 里的 `general.safe_mode` 为 `false`。给 AI 的安装结果应包括实际安装路径、两个 DLL 的日志结果，以及游戏内入口是否验证过。

## 房间和培育规则

五房按游戏画面左右分配。阁楼虽然有 136 格，但斜屋顶没有天花板挂点，优先放食物储存箱。两间左房留给培育。详见[房屋升级说明](https://mewgenics.wiki.gg/wiki/House)。

| 用途 | 房间 | 家具目标 |
|---|---|---|
| B 核心种猫 | 一楼左房 | 舒适目标 10、健康 1、刺激 32，禁育上限 0 |
| A 洗血改良 | 二楼左房 | 舒适目标 10、健康 1、刺激 25，禁育上限 0 |
| C 展示／待战 | 一楼右房 | 禁育、健康 1，尽量补全屋吸引至 75 |
| D 储粮／野猫预筛 | 阁楼 | 优先放食物箱，舒适 3、健康 1。全屋吸引低于 75 时可安排两个无关始祖 |
| E 变异 | 二楼右房 | 禁育、舒适 3、健康 1，同时提高变异 |

按一次 **F8** 会依次执行下面三步。

1. **调配家具**。将阁楼以外可移动的食物箱收回库存。右房和阁楼有多余的舒适、刺激家具时，也会调给培育房。保留固定家具、自动喂食器及必要的支撑物，调配时兼顾原房的舒适、健康目标。
2. **逐间优化**。按 B → A → C → E → D 调用 Auto Furniture。A、B 舒适度达到 10 后仍继续提升。B 首轮给 A 留出舒适家具，A 摆完后 B 再尝试利用余量。食物箱先留给阁楼，阁楼按实际库存优化储粮容量。
3. **补空位**。按阁楼 → 一楼右 → 二楼右 → 二楼左 → 一楼左的顺序，尝试把剩余食物箱和其他家具添到空位。保留已优化的摆放，多试几种顺序，优先选占用格数更多的结果。面积相同时优先多放几件。全部补位后还有食物箱留在库存时，完成提示会显示未放置的箱子数量。

根据[繁殖机制](https://mewgenics.wiki.gg/wiki/Breeding)，同一间房从第 5 只猫开始每多一只扣 1 点舒适度。A、B 各安排一对，不触发拥挤扣减。舒适度影响配对机会，刺激度影响后代继承。

表中的最低目标对应原版的 Min。F8 临时开启「包含功能家具」，单间面板保留你原来的设置。补位时跳过会降低已计入属性、突破上限或不符合支撑要求的家具。搜索有时间限制，整理完成后仍可能留有空格和库存。

- 使用报告的自然培育路线，默认关闭「后代遗传全七辅助」。种子期 B 房优先选择合计覆盖七项的组合，同等条件下优先给 A 房留出可同时培育的另一对。再按覆盖数、重叠数、双方七属性数差距和预计后代 COI 排序。
- A 房先让全七猫和无关新种源配对，再从族谱识别半血后代，和另一侧全七种猫配对。第二步须有原配对和当前配对的已知 COI，且预计 COI 至少减半。缺少原全七亲本的属性时不认定洗血。已有合格的双全七核心对时，先锁定 B 房，A 房从剩余猫中培养继任者。
- B 房只安排预计后代 COI 已知且不超过 0.20 的非亲子组合。优先安排双全七。快照只有年龄，按报告的平均寿命约 25 天、预留 5 天接班，默认满 20 天时优先让较年轻的合格组合接班。年龄未知不触发高龄判断。
- 从当前在册猫和族谱重建进度。确认一轮产生了全七后代且其自身 COI 高于 0.15 时，优先让它引入新种源，推进第二轮。已完成的配对退出本轮 A 房候选。重复预览不推进进度，缺少关键祖先数据时不能还原轮次。两轮后仍按实际预计后代 COI 选核心，不保证达到报告中的模拟均值。
- A 房预计后代 COI 上限为 0.4375。种子期亲子回交必须增加重叠并保留亲本缺少的七属性。洗血中只有已确认的全七与五项七组合产出六项七后代，且原组合有猫魅力为 5 或满 20 天，才允许用该后代和全七亲本应急回交。缺少配对 COI 的组合不参与选择。
- 保留玩家设置的猫保护和固定房间。五房版关闭上游自动超额淘汰。战斗猫仍由原有评分系统推荐，玩家自行决定出征队伍。
- 分房按猫 ID 匹配当前猫舍和已保存的族谱。先把新野猫领进屋并正常保存，再进入候选池。如果提示「存档无法区分」，请把重复的存档副本移到游戏存档目录外。族谱里缺失的祖先或配对记录仍保持未知。

## 使用

1. 进五房存档，点左上角的锤子和扳手进入家具布置模式，关闭已打开的单间家具面板，再按 **F8**。整理期间可以按 **Esc** 取消。若当前房间已提交，待游戏刷新并完成复查后停止，复查失败仍按原流程撤销当前房。已完成的操作会保留，中途取消可能有食物箱和其他家具暂留库存，再按 F8 可重新整理。
2. 调配后每间房使用房内家具和当时的闲置库存。只有一件闲置禁育家具时，优先给 C 房。已经放在 E 房的雕像留在 E 房。缺少禁育的房间也会摆家具，分猫时最多住一只。两间都缺时各限一只。固定住猫或容量导致安全位置不足时，游戏会提示缺禁育家具，自动整理会在搬猫前停止。A、B 刺激不足或舒适度未达到 10 时仍可配种。自动分猫要求配种房舒适度至少为 3，这是本模组的保底设置。
3. 退出家具模式，正常保存一次。点 **自动整理猫舍**，等搬猫和清便完成，再点游戏的「过夜」。以后家具没有变化时，直接点猫舍按钮即可。
4. 想挑出征队时点 AutoCattery 的 **次日战斗猫推荐**。已有 AutoCattery 用户配置会覆盖新的默认值。需要单击执行时，F10 的「只读模式」关、「单击执行模式」开，`user_config.json` 中的 `general.safe_mode` 为 `false`。

## 从源码构建

需要新的 GitHub 安装包时，在待打包的提交上创建 tag，然后推送该 tag，例如 `git tag -a v0.1.0-beta.2 -m "CatMod v0.1.0-beta.2"` 和 `git push origin v0.1.0-beta.2`。

随工作区提供的 Windows x64 ZIP 是交叉编译测试包。已验证二进制和界面资源，并离线验证了 F8 五房执行、缺禁育家具时按单猫房分配，以及单击整理分批执行。首次进游戏请用备份存档验证摆放、搬猫、清便和推荐入口。

自行构建需要 Python 3.12+、Visual Studio 2022 的桌面 C++ 工具、CMake 3.25+ 和 Zig 0.15.2。

```powershell
python tools/build_windows.py --game "D:\Steam\steamapps\common\Mewgenics\Mewgenics.exe" --zig "D:\zig\zig.exe"
```

命令校验游戏和上游源码包，运行五房配种、家具求解和家具流程测试，通过后构建 `dist/CatMod-Windows-x64-beta.zip`。`--game` 可省略，GitHub Actions 使用仓库中固定的游戏校验数据。两种构建都保留启动时的游戏版本、函数入口和界面资源校验。加 `--zig-cattery` 可使用和 GitHub Actions 相同的 Zig 构建方式。生成的 ZIP 按上面的安装步骤使用。

若已有上游源码，可先运行 `python tools/prepare_sources.py --cattery-source <AutoCattery目录> --furniture-source <mewgenics-mods目录> --output .build/prepared`，再给构建命令加 `--prepared .build/prepared`。AutoCattery 使用 v0.5.35 完整正式版源码包，家具源码固定在 `5b28c8d14e71e340f0e6d705e09a1918fc470f2d`。

代码复用 [AutoCattery v0.5.35](https://github.com/yun-666-666/Mewgenics-AutoCattery/releases/tag/v0.5.35) 的只读快照、战斗评分、猫舍按钮、搬猫及清便适配器，以及 [Auto Furniture v0.2.3](https://github.com/anitosq/mewgenics-mods/tree/5b28c8d14e71e340f0e6d705e09a1918fc470f2d/mods/auto-furniture) 的家具几何求解和原生摆放事务。安装包包含上游的许可说明。
