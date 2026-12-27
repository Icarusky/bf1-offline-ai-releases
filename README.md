# BF1 Bot AI (`bf1-offline-ai-releases`)

Battlefield 1 离线单机 / 本地局域网自定义人机（Bot）战术 AI 行为优化工具源码与发布仓库。

> **Notice / 免责声明**
> - 本项目为非商业开源社区工具，仅用于 **Battlefield 1 离线单机与本地局域网自定义人机（Bot）对局** 的 AI 行为调优与战术研究，不面向多人联机环境。
> - 本仓库**不包含**任何受版权保护的游戏本体文件或第三方基础 DLL。
> - *Battlefield 1* is a trademark of Electronic Arts Inc. / DICE. This is an independent community project and is not affiliated with, endorsed by, or sponsored by EA or DICE.

---

## 项目结构 / Repository Structure

- `v04_brain/` & `v05_brain/`：C++17 步兵与载具战术 AI 大脑源码、单元测试（`258+` / `264+` 用例）与 MSVC 构建脚本（`build.bat`）
  - 含分档拟真枪感与侦查远距离弹道修正（`vu_combat.cpp`）、战区态势与高阶侧翼/正面协同调度（`l1_director.cpp`）、烟幕视线遮挡、非支援兵残血掩体趴地、突击拐角炸药、服务端载具让座、自定义名称库（`bot_identity.cpp`）等模块
- `scripts/webui/`：启动器 Fluent Design 前端界面（`index.html` / `app.js` / `style.css`）
- `scripts/sign_manifest.py` & `scripts/test_manifest_signing.py`：`Ed25519` 热更新清单离线签名工具与自动化验签单测
- `scripts/v05_port_sync.py`：单源 C++ 代码跨版本同步工具
- `data/`：内置默认经典名称池（`bot_names.default.txt`）与中国玩家风格名称池（`bot_names_cn.txt`，差分脱敏生成）
- `update_manifest.json`：最新版本元数据、`SHA-256` 校验值与 `Ed25519` 数字签名（`v2.1.2+`）
- `CHANGELOG.md`：各版本更新说明
- `SECURITY.md`：热更新验签公钥与安全核验说明

---

## 下载与更新 / Download & Updates

- **首次安装**：前往右侧 **[Releases](https://github.com/Icarusky/bf1-offline-ai-releases/releases)** 下载最新 `BF1BotAI-Portable-v*.zip`，解压后运行 `BF1BotLauncher.exe`。
- **增量热更新**：启动器自动拉取 `update_manifest.json`，校验 **Ed25519 数字签名（`v2.1.2+`）** 与 **文件体积 + `SHA-256`** 后自动备份旧文件并应用增量补丁，支持一键无损回滚。
- **SmartScreen 提示**：`BF1BotLauncher.exe` 由 PyInstaller 打包且未购买商业代码签名，首次运行如遇 Windows SmartScreen 蓝框，核对 Release 页 `SHA-256` 后点击「更多信息 → 仍要运行」即可。

---

## 编译 C++ 大脑与运行单测 / Building C++ Brains (Windows / MSVC)

在安装了 Visual Studio Build Tools（MSVC x64）的 Windows 环境下：

```bat
cd v04_brain && build.bat
cd ..05_brain && build.bat
```

运行热更新 `Ed25519` 签名验真单测（需 `pip install cryptography`）：

```bash
python scripts/test_manifest_signing.py
```

---

## 许可证 / License

- 本仓库内所有原创源代码（C++ AI 大脑、WebUI 前端、工具脚本与配置文件）均采用 **[MIT License](LICENSE)** 开源发布，按“现状（AS IS）”提供，不附带任何明示或暗示担保。
- All original source code in this repository is released under the [MIT License](LICENSE), provided "AS IS" without warranty of any kind.
