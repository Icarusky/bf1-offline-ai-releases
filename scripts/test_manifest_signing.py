#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""test_manifest_signing.py -- Acceptance tests for v2.1.2 Ed25519 manifest signing & verification.

Covers all 4 mandatory gates + key-file blacklist check:
  1. Valid Ed25519 signature passes (direct API + local HTTP check_remote)
  2. Tampering 1 byte in sha256 or download_url is hard-rejected
  3. Wrong public key / forged signature / missing signature is hard-rejected
  4. check_release_bundle & patch_updater blacklists block *.pem / *.key / *private*key* / .bf1_keys
  5. Optional (--exe <path>): standalone Python-free BF1BotLauncher.exe verifies valid & rejects tampered manifests
"""
from __future__ import annotations

import argparse
import base64
import copy
import json
import os
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

SCRIPTS_DIR = Path(__file__).resolve().parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import check_release_bundle  # noqa: E402
import patch_updater  # noqa: E402


def _make_signed_fixture(priv: Ed25519PrivateKey, key_id: str = "test-v1") -> tuple[dict, dict[str, str]]:
    manifest = {
        "schema_version": 1,
        "latest_version": "2.1.2",
        "tag": "v2.1.2",
        "channel": "stable",
        "released_at": "2026-12-27",
        "notes": "security test",
        "download_url": "https://github.com/Icarusky/bf1-offline-ai-releases/releases/download/v2.1.2/bf1-ai-patch-v2.1.2.zip",
        "download_urls": [
            "https://github.com/Icarusky/bf1-offline-ai-releases/releases/download/v2.1.2/bf1-ai-patch-v2.1.2.zip"
        ],
        "sha256": "A" * 64,
        "size": 2178898,
        "size_bytes": 2178898,
    }
    payload = patch_updater.build_manifest_canonical_payload(manifest)
    sig = priv.sign(payload)
    manifest["sig_alg"] = "ed25519"
    manifest["sig_key_id"] = key_id
    manifest["signature"] = base64.b64encode(sig).decode("ascii")
    pub_b64 = base64.b64encode(priv.public_key().public_bytes_raw()).decode("ascii")
    return manifest, {key_id: pub_b64}


def test_case_1_valid_signature() -> None:
    priv = Ed25519PrivateKey.generate()
    manifest, pub_map = _make_signed_fixture(priv)
    res = patch_updater.verify_manifest_signature(manifest, public_keys=pub_map, require_signature=True)
    assert res["verified"] is True and res["sig_alg"] == "ed25519" and res["sig_key_id"] == "test-v1"

    # Also test end-to-end check_remote over local HTTP server
    body_bytes = json.dumps(manifest).encode("utf-8")

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body_bytes)

        def log_message(self, format, *args):
            return

    srv = HTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    try:
        with tempfile.TemporaryDirectory() as td:
            (Path(td) / "version.json").write_text(json.dumps({"version": "2.1.1"}), encoding="utf-8")
            rem = patch_updater.check_remote(
                f"http://127.0.0.1:{port}/update_manifest.json",
                base_dir=td,
                use_mirror=False,
                require_signature=True,
                public_keys=pub_map,
            )
            assert rem["ok"] is True and rem["signature_verified"] is True and rem["has_update"] is True
    finally:
        srv.shutdown()
        srv.server_close()
    print("[PASS] Case 1: 合法 Ed25519 签名（直验 + HTTP check_remote）通过")


def test_case_2_tamper_1_byte() -> None:
    priv = Ed25519PrivateKey.generate()
    manifest, pub_map = _make_signed_fixture(priv)

    # 2a. Tamper 1 byte in sha256
    m_sha = copy.deepcopy(manifest)
    m_sha["sha256"] = "B" + "A" * 63
    try:
        patch_updater.verify_manifest_signature(m_sha, public_keys=pub_map, require_signature=True)
        raise AssertionError("Tampered sha256 unexpectedly passed!")
    except patch_updater.ManifestSignatureError as exc:
        assert "校验失败" in str(exc)

    # 2b. Tamper 1 byte in download_url
    m_url = copy.deepcopy(manifest)
    m_url["download_url"] = m_url["download_url"].replace("v2.1.2.zip", "v2.1.3.zip")
    try:
        patch_updater.verify_manifest_signature(m_url, public_keys=pub_map, require_signature=True)
        raise AssertionError("Tampered download_url unexpectedly passed!")
    except patch_updater.ManifestSignatureError as exc:
        assert "校验失败" in str(exc)

    # 2c. Tamper 1 byte in size_bytes
    m_sz = copy.deepcopy(manifest)
    m_sz["size_bytes"] = m_sz["size_bytes"] + 1
    try:
        patch_updater.verify_manifest_signature(m_sz, public_keys=pub_map, require_signature=True)
        raise AssertionError("Tampered size_bytes unexpectedly passed!")
    except patch_updater.ManifestSignatureError as exc:
        assert "校验失败" in str(exc)

    print("[PASS] Case 2: 篡改 sha256 / download_url / size_bytes 1 字节全部被硬拦截")


def test_case_3_wrong_pubkey_and_forged_sig() -> None:
    priv = Ed25519PrivateKey.generate()
    wrong_priv = Ed25519PrivateKey.generate()
    manifest, pub_map = _make_signed_fixture(priv)

    # 3a. Wrong public key
    wrong_pub_b64 = base64.b64encode(wrong_priv.public_key().public_bytes_raw()).decode("ascii")
    try:
        patch_updater.verify_manifest_signature(manifest, public_keys={"test-v1": wrong_pub_b64}, require_signature=True)
        raise AssertionError("Wrong pubkey unexpectedly passed!")
    except patch_updater.ManifestSignatureError:
        pass

    # 3b. Forged 64-byte signature
    m_forged = copy.deepcopy(manifest)
    m_forged["signature"] = base64.b64encode(b"\x42" * 64).decode("ascii")
    try:
        patch_updater.verify_manifest_signature(m_forged, public_keys=pub_map, require_signature=True)
        raise AssertionError("Forged signature unexpectedly passed!")
    except patch_updater.ManifestSignatureError:
        pass

    # 3c. Missing signature when required
    m_nosig = copy.deepcopy(manifest)
    m_nosig.pop("signature", None)
    try:
        patch_updater.verify_manifest_signature(m_nosig, public_keys=pub_map, require_signature=True)
        raise AssertionError("Unsigned manifest unexpectedly passed!")
    except patch_updater.ManifestSignatureError:
        pass

    # 3d. Unknown key_id
    m_unk = copy.deepcopy(manifest)
    m_unk["sig_key_id"] = "rogue-key"
    try:
        patch_updater.verify_manifest_signature(m_unk, public_keys=pub_map, require_signature=True)
        raise AssertionError("Unknown key_id unexpectedly passed!")
    except patch_updater.ManifestSignatureError:
        pass

    print("[PASS] Case 3: 错公钥 / 伪造签名 / 缺签名 / 未知 key_id 全部被硬拦截")


def test_blacklist_blocks_private_keys() -> None:
    samples = [
        "release_private.pem",
        "scripts/release_private.pem",
        "data/my_private_key.txt",
        "certs/sign.key",
        ".bf1_keys/release_private.pem",
    ]
    for rel in samples:
        assert patch_updater.check_blacklist(rel) is not None, f"patch_updater failed to block: {rel}"
        assert check_release_bundle._check_blacklist_path(rel) is not None, f"check_release_bundle failed to block: {rel}"
    print("[PASS] Blacklist: check_release_bundle & patch_updater 100% 拦截 *.pem / *.key / *private*key* / .bf1_keys")


def test_case_4_frozen_exe(exe_path: Path, signed_manifest_path: Path) -> None:
    exe_path = exe_path.expanduser().resolve()
    signed_manifest_path = signed_manifest_path.expanduser().resolve()
    assert exe_path.is_file(), f"Missing frozen exe: {exe_path}"
    assert signed_manifest_path.is_file(), f"Missing signed manifest: {signed_manifest_path}"

    # Strip host Python paths from environment to guarantee zero host-Python dependency
    clean_env = {
        k: v
        for k, v in os.environ.items()
        if k.upper() not in ("PYTHONHOME", "PYTHONPATH", "PYTHONSTARTUP")
    }
    clean_env["PATH"] = r"C:\Windows\System32;C:\Windows"

    r_ok = subprocess.run(
        [str(exe_path), "--run-module", "patch_updater", "verify-manifest", "--manifest", str(signed_manifest_path)],
        env=clean_env,
        capture_output=True,
        text=True,
        timeout=30,
    )
    assert r_ok.returncode == 0, f"Frozen EXE valid verify failed: rc={r_ok.returncode} out={r_ok.stdout} err={r_ok.stderr}"

    # Tamper 1 byte in temp copy and confirm frozen EXE hard-rejects it
    with tempfile.TemporaryDirectory(prefix="bf1_frozen_sig_test_") as td:
        tampered = json.loads(signed_manifest_path.read_text(encoding="utf-8-sig"))
        tampered["sha256"] = ("0" if tampered["sha256"][0] != "0" else "1") + tampered["sha256"][1:]
        t_path = Path(td) / "tampered_manifest.json"
        t_path.write_text(json.dumps(tampered, ensure_ascii=False, indent=2), encoding="utf-8")
        r_bad = subprocess.run(
            [str(exe_path), "--run-module", "patch_updater", "verify-manifest", "--manifest", str(t_path)],
            env=clean_env,
            capture_output=True,
            text=True,
            timeout=30,
        )
        assert r_bad.returncode != 0, f"Frozen EXE failed to reject tampered manifest! out={r_bad.stdout}"

    print(f"[PASS] Case 4: 冻结版脱 Python EXE ({exe_path.name}) 验签放行合法清单 & 硬拦截篡改清单均通过")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="", help="Optional frozen BF1BotLauncher.exe path for Case 4")
    ap.add_argument("--signed-manifest", default="", help="Signed update_manifest.json path for Case 4")
    args = ap.parse_args()

    test_case_1_valid_signature()
    test_case_2_tamper_1_byte()
    test_case_3_wrong_pubkey_and_forged_sig()
    test_blacklist_blocks_private_keys()
    if args.exe and args.signed_manifest:
        test_case_4_frozen_exe(Path(args.exe), Path(args.signed_manifest))
    print("[ALL PASS] Ed25519 热更新签名验收门禁全部通过")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
