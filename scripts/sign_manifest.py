#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""sign_manifest.py -- Offline Ed25519 key generator and update_manifest.json signer.

Security rules:
- Uses `cryptography` (Ed25519PrivateKey / Ed25519PublicKey) exclusively; never hand-rolls crypto.
- Private key MUST live strictly outside the project workspace (default: %USERPROFILE%\\.bf1_keys\\release_private.pem).
- Never prints or logs private key material.
"""
from __future__ import annotations

import argparse
import base64
import json
import os
import subprocess
import sys
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

SCRIPT_DIR = Path(__file__).resolve().parent
WORKSPACE_ROOT = SCRIPT_DIR.parent
DEFAULT_KEY_DIR = Path.home() / ".bf1_keys"
DEFAULT_KEY_FILE = DEFAULT_KEY_DIR / "release_private.pem"
DEFAULT_KEY_ID = "bf1-rel-2026-v1"

if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))


def _ensure_outside_workspace(target: Path) -> None:
    resolved = target.expanduser().resolve()
    ws = WORKSPACE_ROOT.resolve()
    try:
        resolved.relative_to(ws)
    except ValueError:
        return
    raise SystemExit(
        f"[BLOCKED] 安全红线拦截：私钥目录严禁位于项目工作区内！target={resolved}, workspace={ws}"
    )


def _lock_windows_acl(path: Path) -> None:
    if os.name != "nt":
        try:
            os.chmod(path, 0o600)
        except OSError:
            pass
        return
    user = os.environ.get("USERNAME") or ""
    if not user:
        return
    try:
        subprocess.run(
            ["icacls", str(path), "/inheritance:r", "/grant:r", f"{user}:(R,W)"],
            capture_output=True,
            text=True,
            check=False,
        )
    except OSError:
        pass


def cmd_gen_key(out_dir: Path, key_id: str, force: bool = False) -> int:
    out_resolved = out_dir.expanduser().resolve()
    _ensure_outside_workspace(out_resolved)
    out_resolved.mkdir(parents=True, exist_ok=True)
    priv_path = out_resolved / "release_private.pem"
    pub_path = out_resolved / f"release_public_{key_id}.b64"

    if priv_path.exists() and not force:
        priv = serialization.load_pem_private_key(priv_path.read_bytes(), password=None)
        if not isinstance(priv, Ed25519PrivateKey):
            raise SystemExit(f"[ERROR] 现有密钥并非 Ed25519 私钥: {priv_path}")
        raw_pub = priv.public_key().public_bytes(
            encoding=serialization.Encoding.Raw,
            format=serialization.PublicFormat.Raw,
        )
        pub_b64 = base64.b64encode(raw_pub).decode("ascii")
        pub_path.write_text(pub_b64 + "\n", encoding="utf-8")
        print(f"[INFO] 复用现有离线私钥（未覆盖）: {priv_path}")
        print(f"[PUBLIC_KEY] key_id={key_id} base64={pub_b64}")
        return 0

    priv = Ed25519PrivateKey.generate()
    pem_bytes = priv.private_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PrivateFormat.PKCS8,
        encryption_algorithm=serialization.NoEncryption(),
    )
    priv_path.write_bytes(pem_bytes)
    _lock_windows_acl(priv_path)

    raw_pub = priv.public_key().public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )
    pub_b64 = base64.b64encode(raw_pub).decode("ascii")
    pub_path.write_text(pub_b64 + "\n", encoding="utf-8")
    print(f"[OK] 已在工作区外生成 Ed25519 离线私钥: {priv_path}")
    print(f"[OK] 已导出公钥副本: {pub_path}")
    print(f"[PUBLIC_KEY] key_id={key_id} base64={pub_b64}")
    return 0


def sign_manifest_file(
    manifest_path: Path,
    key_path: Path,
    key_id: str,
    out_path: Path | None = None,
) -> dict:
    import patch_updater  # noqa: E402

    key_resolved = key_path.expanduser().resolve()
    _ensure_outside_workspace(key_resolved)
    if not key_resolved.is_file():
        raise FileNotFoundError(f"未找到离线签名私钥: {key_resolved}")

    priv = serialization.load_pem_private_key(key_resolved.read_bytes(), password=None)
    if not isinstance(priv, Ed25519PrivateKey):
        raise ValueError(f"密钥类型非法（需要 Ed25519 私钥）: {key_resolved}")

    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    if not isinstance(manifest, dict):
        raise ValueError("update_manifest.json 根对象必须为 JSON dict")

    canonical = patch_updater.build_manifest_canonical_payload(manifest)
    sig_bytes = priv.sign(canonical)
    sig_b64 = base64.b64encode(sig_bytes).decode("ascii")

    manifest["sig_alg"] = patch_updater.MANIFEST_SIG_ALG
    manifest["sig_key_id"] = key_id
    manifest["signature"] = sig_b64

    # Self-verify against both the signing key's public key and patch_updater's hardcoded key table
    raw_pub = priv.public_key().public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )
    pub_b64 = base64.b64encode(raw_pub).decode("ascii")
    patch_updater.verify_manifest_signature(
        manifest,
        public_keys={key_id: pub_b64},
        require_signature=True,
    )
    if key_id in patch_updater.ED25519_PUBLIC_KEYS:
        patch_updater.verify_manifest_signature(manifest, require_signature=True)

    dst = (out_path or manifest_path).resolve()
    dst.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return manifest


def cmd_sign(manifest_path: Path, key_path: Path, key_id: str, out_path: Path | None) -> int:
    manifest = sign_manifest_file(manifest_path, key_path, key_id, out_path)
    print(f"[OK] 已完成 Ed25519 清单签名并自校验通过: {out_path or manifest_path}")
    print(f"     version={manifest.get('latest_version')} key_id={manifest.get('sig_key_id')} alg={manifest.get('sig_alg')}")
    print(f"     signature={manifest.get('signature')}")
    return 0


def cmd_verify(manifest_path: Path) -> int:
    import patch_updater  # noqa: E402

    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    res = patch_updater.verify_manifest_signature(manifest, require_signature=True)
    print(f"[OK] Ed25519 清单验签通过: {manifest_path} (key_id={res['sig_key_id']}, alg={res['sig_alg']})")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="BF1 Bot AI 更新清单 Ed25519 离线签名工具")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sp_gen = sub.add_parser("gen-key", help="在工作区外生成 Ed25519 离线签名密钥对")
    sp_gen.add_argument("--out-dir", default=str(DEFAULT_KEY_DIR), help="私钥保存目录（严禁位于工作区内）")
    sp_gen.add_argument("--key-id", default=DEFAULT_KEY_ID, help="密钥标识 ID")
    sp_gen.add_argument("--force", action="store_true", help="强制覆盖已有私钥（谨慎）")

    sp_sign = sub.add_parser("sign", help="使用离线私钥对 update_manifest.json 签名")
    sp_sign.add_argument("--manifest", required=True, help="待签名的 update_manifest.json 路径")
    sp_sign.add_argument("--key", default=os.environ.get("BF1_RELEASE_KEY_PATH", str(DEFAULT_KEY_FILE)), help="离线私钥 PEM 路径")
    sp_sign.add_argument("--key-id", default=DEFAULT_KEY_ID, help="密钥标识 ID")
    sp_sign.add_argument("--out", default="", help="可选输出路径（默认原地更新 manifest）")

    sp_ver = sub.add_parser("verify", help="用客户端内置公钥校验 update_manifest.json 签名")
    sp_ver.add_argument("--manifest", required=True, help="待验签的 update_manifest.json 路径")

    args = parser.parse_args(argv)
    if args.cmd == "gen-key":
        return cmd_gen_key(Path(args.out_dir), args.key_id, force=args.force)
    if args.cmd == "sign":
        return cmd_sign(Path(args.manifest), Path(args.key), args.key_id, Path(args.out) if args.out else None)
    if args.cmd == "verify":
        return cmd_verify(Path(args.manifest))
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
