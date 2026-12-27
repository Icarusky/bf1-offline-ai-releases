# BF1 Offline AI Releases

Battlefield 1 离线单机人机体验优化工具的发布归档与自动更新清单仓库。

## 仓库说明

- `update_manifest.json`：最新版本元数据与 SHA-256 校验值，供启动器检查并拉取增量补丁。
- `CHANGELOG.md`：精简版本更新说明。
- **Releases**：托管轻量增量热更补丁包（`bf1-ai-patch-v*.zip`，约 2 MB）及绿色便携包。

## 使用说明

- 仅适用于离线单机与本地局域网自定义人机对局环境。
- 自动更新前会自动核对文件大小与 SHA-256 校验值，并自动备份旧文件以支持一键回滚。

## Disclaimer
This repository only hosts release archives and update metadata for an **offline single-player / local LAN custom bot AI tuning utility** for Battlefield 1.
- Strictly for offline/LAN bot matches; **not** an online/multiplayer cheat.
- Contains **no** copyrighted game binaries, DRM bypasses, or third-party base DLLs.
