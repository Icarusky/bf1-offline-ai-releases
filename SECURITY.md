# Security Policy / 安全与校验策略

## 1. Scope & Non-Affiliation / 使用范围与声明
This project is an independent, non-commercial community project for **offline single-player and local LAN custom bot AI behavior tuning** in Battlefield 1.
- Strictly limited to offline/LAN custom bot matches; it is intended solely to improve AI bots' tactical behavior and immersion.
- Contains **no** proprietary game files, copyrighted assets, or third-party base DLLs.
- Battlefield 1 is a trademark of Electronic Arts Inc. / DICE. This project is not affiliated with, endorsed by, or sponsored by Electronic Arts Inc. or DICE.

## 2. Release & Hot-Update Integrity (`Ed25519` + `SHA-256`)
Starting from **`v2.1.2`**, remote hot-update metadata (`update_manifest.json`) is protected by an offline **Ed25519** digital signature in addition to per-file and archive **SHA-256** verification:
- **Algorithm**: `ed25519` (powered by Python `cryptography`, zero custom cryptography)
- **Active Public Key ID**: `bf1-rel-2026-v1`
- **Public Key (Base64 raw 32B)**: `cs2LrpQKU1QMMNE1Es7ZqFdPEmNISOACzU4jRGRUDs4=`
- **Locked Signed Fields (Canonical JSON)**: `schema_version`, `latest_version`, `tag`, `channel`, `sha256`, `size_bytes`, `download_url`, `download_urls`
- The private signing key is stored strictly offline outside any Git repository or build workspace.
- Any tampered manifest, forged signature, unknown `sig_key_id`, or `SHA-256` mismatch is **hard-rejected** before installation.

## 3. Windows SmartScreen Notice
Pre-built portable releases (`BF1BotLauncher.exe`) are packaged via PyInstaller without a paid commercial Authenticode certificate. On first launch, Windows SmartScreen may show a warning; verify the `SHA-256` published on the GitHub Release page before running.

## 4. Reporting Security Issues
Please open a GitHub Issue or Security Advisory on this repository if you discover any integrity, parsing, or packaging vulnerability.
