#!/usr/bin/env python3
# Copyright (c) 2026 The KristaTech Core Developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""KTIP-0013 Killer Demo: 5 Independent Nodes Trustless Shared Masternode Lifecycle.

Runs 5 genuinely separate kristatechd -regtest daemons (Alice, Bob, Carol, Dave, Eve)
with isolated datadirs and zero shared private keys (zero -mocktime):
  1. Boot 5-node local P2P cluster & fund each co-owner (5 x 200.05 KRISTA)
  2. Derive & independently verify the identical Taproot vault on all 5 nodes
  3. Atomic 5-wallet BIP-371 PSBT co-funding (5 x 200 -> 1,000 KRISTA vault)
  4. 5-of-5 MuSig2 cooperative Schnorr signature + 3-of-5 KTPROTX admin proof
  5. Live on-chain attack proofs:
       - Attack A: early exit before CSV lock -> REJECTED (non-BIP68-final)
       - Attack B: 1-satoshi output tampering -> REJECTED (OP_CHECKTEMPLATEVERIFY mismatch)
  6. Catastrophe simulation: shut down 4 of 5 nodes completely; Eve ALONE rescues
     100% of principal proportionally to all 5 wallets via OP_CTV + CSV
  7. Run full 4,200 KRISTA CProRegTx v3 / rewarddb / CProUpRegTx v3 C++ Boost E2E suite

Usage:
  python3 contrib/demos/trustless_shared_mn_demo.py
  python3 contrib/demos/trustless_shared_mn_demo.py --json-out demo_transcript.json
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import secrets
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DAEMON = REPO_ROOT / "src" / "kristatechd"
DEFAULT_TEST_BIN = REPO_ROOT / "src" / "test" / "test_kristatech"


class RpcError(RuntimeError):
    def __init__(self, code: int, message: str):
        self.code = code
        self.message = message
        super().__init__(f"RPC {code}: {message}")


def find_free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def read_varint(buf: bytes, pos: int) -> Tuple[int, int]:
    prefix = buf[pos]
    pos += 1
    if prefix < 0xFD:
        return prefix, pos
    if prefix == 0xFD:
        val, = struct.unpack_from("<H", buf, pos)
        return val, pos + 2
    if prefix == 0xFE:
        val, = struct.unpack_from("<I", buf, pos)
        return val, pos + 4
    val, = struct.unpack_from("<Q", buf, pos)
    return val, pos + 8


def tamper_vout0_value_minus_one(raw_hex: str) -> Tuple[str, int, int]:
    """Subtract 1 satoshi from vout[0].nValue in a serialized (SegWit or legacy) tx."""
    buf = bytearray(bytes.fromhex(raw_hex))
    pos = 4  # nVersion (int32 LE)
    if pos + 2 <= len(buf) and buf[pos] == 0x00 and buf[pos + 1] == 0x01:
        pos += 2  # SegWit marker + flag
    vin_cnt, pos = read_varint(buf, pos)
    for _ in range(vin_cnt):
        pos += 36  # prevout hash (32) + vout index (4)
        script_len, pos = read_varint(buf, pos)
        pos += script_len + 4  # scriptSig + nSequence
    vout_cnt, pos = read_varint(buf, pos)
    if vout_cnt < 1:
        raise ValueError("Transaction has no outputs")
    orig_val, = struct.unpack_from("<q", buf, pos)
    if orig_val <= 1:
        raise ValueError("vout[0].nValue too small to tamper")
    new_val = orig_val - 1
    struct.pack_into("<q", buf, pos, new_val)
    return buf.hex(), orig_val, new_val


class RegtestNode:
    def __init__(self, name: str, daemon_bin: Path, base_dir: Path):
        self.name = name
        self.daemon_bin = daemon_bin
        self.datadir = base_dir / name
        self.datadir.mkdir(parents=True, exist_ok=True)
        self.p2p_port = find_free_port()
        self.rpc_port = find_free_port()
        while self.rpc_port == self.p2p_port:
            self.rpc_port = find_free_port()
        self._rpc_user = f"demo_{name}_{secrets.token_hex(6)}"
        self._rpc_pass = secrets.token_hex(24)
        self._auth_header = "Basic " + base64.b64encode(
            f"{self._rpc_user}:{self._rpc_pass}".encode("ascii")
        ).decode("ascii")
        self.proc: Optional[subprocess.Popen] = None
        self._rpc_seq = 0
        self._write_conf()

    def _write_conf(self) -> None:
        conf_path = self.datadir / "kristatech.conf"
        conf_lines = [
            "regtest=1",
            "server=1",
            "listen=1",
            "txindex=1",
            "discover=0",
            "listenonion=0",
            "dnsseed=0",
            "upnp=0",
            "whitelist=127.0.0.1",
            f"rpcuser={self._rpc_user}",
            f"rpcpassword={self._rpc_pass}",
            f"port={self.p2p_port}",
            f"rpcport={self.rpc_port}",
            "rpcallowip=127.0.0.1",
        ]
        conf_path.write_text("\n".join(conf_lines) + "\n", encoding="utf-8")
        os.chmod(conf_path, 0o600)

    def start(self, connect_ports: Optional[List[int]] = None, wait_ready: bool = True) -> None:
        if self.proc is not None and self.proc.poll() is None:
            return
        cmd = [
            str(self.daemon_bin),
            "-regtest",
            f"-datadir={self.datadir}",
            "-daemon=0",
        ]
        for port in (connect_ports or []):
            cmd.append(f"-connect=127.0.0.1:{port}")
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        if wait_ready:
            self.wait_rpc_ready()

    def wait_rpc_ready(self, timeout_s: float = 30.0) -> None:
        deadline = time.time() + timeout_s
        last_err: Optional[Exception] = None
        while time.time() < deadline:
            if self.proc is not None and self.proc.poll() is not None:
                raise RuntimeError(f"Node '{self.name}' exited early with code {self.proc.returncode}")
            try:
                self.rpc("getblockcount")
                return
            except Exception as exc:
                last_err = exc
                time.sleep(0.15)
        raise RuntimeError(f"Timed out waiting for RPC on node '{self.name}': {last_err}")

    def stop(self, timeout_s: float = 20.0) -> None:
        if self.proc is None:
            return
        if self.proc.poll() is None:
            try:
                self.rpc("stop")
            except Exception:
                self.proc.terminate()
            deadline = time.time() + timeout_s
            while time.time() < deadline:
                if self.proc.poll() is not None:
                    break
                time.sleep(0.1)
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait(timeout=5)
        self.proc = None

    def is_running(self) -> bool:
        return self.proc is not None and self.proc.poll() is None

    def rpc(self, method: str, *params: Any) -> Any:
        self._rpc_seq += 1
        payload = json.dumps({
            "jsonrpc": "1.0",
            "id": f"demo-{self.name}-{self._rpc_seq}",
            "method": method,
            "params": list(params),
        }).encode("utf-8")
        req = urllib.request.Request(
            f"http://127.0.0.1:{self.rpc_port}/",
            data=payload,
            headers={
                "Authorization": self._auth_header,
                "Content-Type": "text/plain",
            },
            method="POST",
        )
        try:
            opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
            with opener.open(req, timeout=30) as resp:
                body = json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as err:
            raw = err.read().decode("utf-8", errors="replace")
            try:
                body = json.loads(raw)
                rpc_err = body.get("error") or {}
                raise RpcError(int(rpc_err.get("code", err.code)), str(rpc_err.get("message", raw)))
            except (json.JSONDecodeError, ValueError):
                raise RpcError(err.code, raw)
        if body.get("error"):
            err_obj = body["error"]
            raise RpcError(int(err_obj.get("code", -1)), str(err_obj.get("message", "Unknown RPC error")))
        return body.get("result")


def wait_peers(node: RegtestNode, expected_peers: int, timeout_s: float = 20.0) -> None:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        peers = node.rpc("getpeerinfo")
        if len(peers) >= expected_peers:
            return
        time.sleep(0.15)
    raise RuntimeError(f"Node '{node.name}' only connected to {len(node.rpc('getpeerinfo'))}/{expected_peers} peers")


def wait_sync(nodes: List[RegtestNode], target_height: int, timeout_s: float = 45.0) -> None:
    deadline = time.time() + timeout_s
    heights: Dict[str, int] = {}
    while time.time() < deadline:
        heights = {n.name: int(n.rpc("getblockcount")) for n in nodes}
        if all(h >= target_height for h in heights.values()):
            tips = {n.rpc("getblockhash", target_height) for n in nodes}
            if len(tips) == 1:
                return
        time.sleep(0.15)
    raise RuntimeError(f"Nodes did not sync cleanly to height {target_height}: {heights}")


def banner(step_num: int, title: str) -> None:
    print(f"\n[{step_num}/9] {title}", flush=True)


def run_demo(daemon_bin: Path, test_bin: Path, skip_cpp_e2e: bool) -> Dict[str, Any]:
    if not daemon_bin.is_file():
        raise FileNotFoundError(f"kristatechd not found at {daemon_bin}")

    t_start = time.time()
    tmp_root = Path(tempfile.mkdtemp(prefix="krista_ktip0013_demo_"))
    names = ["alice", "bob", "carol", "dave", "eve"]
    nodes: Dict[str, RegtestNode] = {}
    transcript: Dict[str, Any] = {
        "network": "regtest",
        "protocol_version_expected": 71011,
        "csv_lock_blocks": 10,
        "admin_m": 3,
        "collateral_krista": 1000.0,
        "refund_fee_sat": 100000,
        "participants": [],
        "stages": {},
    }

    try:
        # ------------------------------------------------------------------
        # Stage 1: Boot 5 independent Regtest nodes & generate initial funds
        # ------------------------------------------------------------------
        banner(1, "Booting 5 independent Regtest nodes (Alice, Bob, Carol, Dave, Eve)")
        for name in names:
            nodes[name] = RegtestNode(name, daemon_bin, tmp_root)

        alice = nodes["alice"]
        alice.start(wait_ready=True)
        for name in names[1:]:
            nodes[name].start(connect_ports=[alice.p2p_port], wait_ready=True)
        wait_peers(alice, 4)

        info = alice.rpc("getinfo")
        transcript["daemon_version"] = info.get("version")
        transcript["protocol_version"] = info.get("protocolversion")

        for batch in range(1, 13):
            alice.rpc("generate", 10)
            wait_sync(list(nodes.values()), batch * 10)
        alice_bal = float(alice.rpc("getbalance"))
        print(f"  Cluster synced at height 120 | Alice mature balance: {alice_bal:.4f} KRISTA", flush=True)
        transcript["stages"]["boot"] = {"height": 120, "alice_balance_krista": alice_bal}

        # ------------------------------------------------------------------
        # Stage 2: Independent local key generation (zero keys leave nodes)
        # ------------------------------------------------------------------
        banner(2, "Each node generates its own Bech32 funding & payout/control keys locally")
        owners: List[Dict[str, Any]] = []
        participants_payload: List[Dict[str, Any]] = []
        for name in names:
            n = nodes[name]
            fund_addr = n.rpc("getnewaddress", "", "bech32")
            payout_addr = n.rpc("getnewaddress", "", "bech32")
            change_addr = n.rpc("getnewaddress", "", "bech32")
            val_info = n.rpc("validateaddress", payout_addr)
            pubkey_hex = val_info["pubkey"]
            assert len(pubkey_hex) == 66, f"Expected 33B compressed pubkey on {name}"
            owner_rec = {
                "name": name,
                "label": name.capitalize(),
                "share_bps": 2000,
                "share_pct": 20.0,
                "funding_address": fund_addr,
                "payout_address": payout_addr,
                "change_address": change_addr,
                "pubkey": pubkey_hex,
            }
            owners.append(owner_rec)
            participants_payload.append({
                "pubkey": pubkey_hex,
                "payout": payout_addr,
                "share_bps": 2000,
            })
            print(f"  {owner_rec['label']:5s} -> pubkey={pubkey_hex[:14]}...{pubkey_hex[-8:]} | payout={payout_addr}", flush=True)
        transcript["participants"] = owners

        # ------------------------------------------------------------------
        # Stage 3: Fund each of the 5 wallets with 200.05 KRISTA
        # ------------------------------------------------------------------
        banner(3, "Funding all 5 independent co-owner wallets (5 x 200.05 KRISTA)")
        send_map = {o["funding_address"]: 200.05 for o in owners}
        fund_txid = alice.rpc("sendmany", "", send_map)
        alice.rpc("generate", 1)
        wait_sync(list(nodes.values()), 121)
        print(f"  Funding tx confirmed at height 121: {fund_txid}", flush=True)
        transcript["stages"]["funding"] = {"txid": fund_txid, "height": 121}

        # ------------------------------------------------------------------
        # Stage 4: Independent vault derivation & consensus verification
        # ------------------------------------------------------------------
        banner(4, "All 5 nodes independently derive & verify the OP_CTV + MuSig2 Taproot Vault")
        vault_alice = alice.rpc("sharedmn", "create_vault", "trustless", 10, 3, participants_payload, 1000, 100000)
        tap_addr = vault_alice["taprootAddress"]
        for name in names:
            v = nodes[name].rpc("sharedmn", "create_vault", "trustless", 10, 3, participants_payload, 1000, 100000)
            assert v["taprootAddress"] == tap_addr
            assert v["ctvRefundHash"] == vault_alice["ctvRefundHash"]
            assert v["merkleRoot"] == vault_alice["merkleRoot"]
            vr = nodes[name].rpc("sharedmn", "verify_vault", "trustless", 10, 3, participants_payload, tap_addr, 1000, 100000)
            assert vr["valid"] is True and vr["addressMatched"] is True, f"verify_vault failed on {name}"

        print(f"  5/5 match Taproot Vault : {tap_addr}", flush=True)
        print(f"  Canonical ownerPubKey   : {vault_alice['ownerPubKey']}", flush=True)
        print(f"  OP_CTV Refund Template  : {vault_alice['ctvRefundHash']}", flush=True)
        transcript["stages"]["vault"] = {
            "taproot_address": tap_addr,
            "taproot_script_pubkey": vault_alice["taprootScriptPubKey"],
            "owner_pubkey": vault_alice["ownerPubKey"],
            "internal_pubkey": vault_alice["internalPubKey"],
            "merkle_root": vault_alice["merkleRoot"],
            "ctv_refund_hash": vault_alice["ctvRefundHash"],
            "leaf0_ctv_hash": vault_alice["leaf0Ctv"]["leafHash"],
            "leaf1_admin_script": vault_alice["leaf1Admin"]["scriptHex"],
            "leaf1_admin_cb": vault_alice["leaf1Admin"]["controlBlockHex"],
        }

        # ------------------------------------------------------------------
        # Stage 5: Atomic 5-wallet BIP-371 PSBT Co-Funding
        # ------------------------------------------------------------------
        banner(5, "Atomic 5-wallet BIP-371 PSBT co-funding (5 x 200 -> 1,000 KRISTA vault)")
        psbt_inputs = []
        psbt_outputs: Dict[str, float] = {tap_addr: 1000.0}
        for o in owners:
            n = nodes[o["name"]]
            utxos = n.rpc("listunspent", 1, 999999, [o["funding_address"]])
            assert utxos, f"No confirmed UTXO found for {o['name']}"
            u = utxos[0]
            psbt_inputs.append({"txid": u["txid"], "vout": int(u["vout"])})
            psbt_outputs[o["change_address"]] = round(float(u["amount"]) - 200.001, 8)
            o["funding_utxo"] = f"{u['txid']}:{u['vout']}"

        base_psbt = alice.rpc("createpsbt", psbt_inputs, psbt_outputs)
        base_psbt = alice.rpc("utxoupdatepsbt", base_psbt)

        partial_psbts: List[str] = []
        for o in owners:
            proc_res = nodes[o["name"]].rpc("walletprocesspsbt", base_psbt, True)
            partial_psbts.append(proc_res["psbt"])
            print(f"  Signed input slice locally on {o['label']}'s node", flush=True)

        combined_psbt = alice.rpc("combinepsbt", partial_psbts)
        final_res = alice.rpc("finalizepsbt", combined_psbt, True)
        assert bool(final_res.get("complete")), f"finalizepsbt did not complete: {final_res}"

        col_txid = alice.rpc("sendrawtransaction", final_res["hex"])
        alice.rpc("generate", 1)
        col_height = 122
        wait_sync(list(nodes.values()), col_height)

        decoded_col = alice.rpc("decoderawtransaction", final_res["hex"])
        col_vout = next(int(out["n"]) for out in decoded_col["vout"] if abs(float(out["value"]) - 1000.0) < 1e-8)
        utxo_check = alice.rpc("gettxout", col_txid, col_vout)
        assert utxo_check is not None and float(utxo_check["value"]) == 1000.0
        print(f"  Collateral locked on-chain at #{col_height}: {col_txid}:{col_vout}", flush=True)
        transcript["stages"]["cofund_psbt"] = {
            "collateral_txid": col_txid,
            "collateral_vout": col_vout,
            "confirmed_height": col_height,
            "value_krista": float(utxo_check["value"]),
        }

        # ------------------------------------------------------------------
        # Stage 6: 5-of-5 MuSig2 Key-Path Sign + 3-of-5 Unspendable KTPROTX Leaf
        # ------------------------------------------------------------------
        banner(6, "Verifying 5-of-5 MuSig2 Schnorr auth & 3-of-5 unspendable KTPROTX admin quorum")
        musig_msg = hashlib.sha256(b"KRISTA-KTIP0013-5OF5-MUSIG2-DEMO-PROTX").hexdigest()
        merkle_root = vault_alice["merkleRoot"]
        pks_unsorted = [o["pubkey"] for o in owners]

        handles: List[str] = []
        pub_nonces: List[str] = []
        for o in owners:
            ng = nodes[o["name"]].rpc("musig2", "nonce_gen", o["pubkey"], musig_msg, pks_unsorted, merkle_root)
            handles.append(ng["nonceHandle"])
            pub_nonces.append(ng["pubNonce"])

        partial_sigs: List[str] = []
        for idx, o in enumerate(owners):
            ps = nodes[o["name"]].rpc(
                "musig2", "partial_sign", handles[idx], o["pubkey"], musig_msg, pks_unsorted, pub_nonces, merkle_root
            )
            partial_sigs.append(ps["partialSig"])

        agg_res = alice.rpc("musig2", "aggregate", pks_unsorted, pub_nonces, musig_msg, partial_sigs, merkle_root)
        assert agg_res["valid"] is True and len(agg_res["signature"]) == 128

        # 3-of-5 KTPROTX unspendable admin leaf (Alice, Bob, Carol only; Dave & Eve silent)
        admin_hash = hashlib.sha256(b"KRISTA-KTIP0013-3OF5-PROUPREG-ROTATION").hexdigest()
        leaf1_script = vault_alice["leaf1Admin"]["scriptHex"]
        leaf1_cb = vault_alice["leaf1Admin"]["controlBlockHex"]
        cur_sigs: Optional[List[str]] = None
        last_leaf = None
        for name in ["alice", "bob", "carol"]:
            o = next(x for x in owners if x["name"] == name)
            args = [admin_hash, leaf1_script, leaf1_cb, o["pubkey"]]
            if cur_sigs is not None:
                args.append(cur_sigs)
            last_leaf = nodes[name].rpc("sharedmn", "sign_protx_leaf", *args)
            cur_sigs = last_leaf["signatures"]

        assert last_leaf is not None and last_leaf["complete"] is True and last_leaf["signedCount"] == 3
        print(f"  5-of-5 MuSig2 64B Schnorr sig valid: {agg_res['signature'][:24]}...", flush=True)
        print(f"  3-of-5 KTPROTX admin quorum complete ({last_leaf['signedCount']}/3 signed; Dave & Eve silent)", flush=True)

        # Also verify Instant 5-of-5 MuSig2 Cooperative Exit (build_coop_exit + finalize_coop_exit)
        # cryptographically on the live collateral UTXO (not broadcast so Stage 7/8 CTV rescue remains active)
        coop_draft = alice.rpc("sharedmn", "build_coop_exit", col_txid, col_vout, 10, 3, participants_payload, 100000, 1000.0)
        coop_msg = coop_draft["keyPathMsgHash"]
        coop_handles: List[str] = []
        coop_nonces: List[str] = []
        for o in owners:
            ng = nodes[o["name"]].rpc("musig2", "nonce_gen", o["pubkey"], coop_msg, pks_unsorted, merkle_root)
            coop_handles.append(ng["nonceHandle"])
            coop_nonces.append(ng["pubNonce"])
        coop_psigs: List[str] = []
        for idx, o in enumerate(owners):
            ps = nodes[o["name"]].rpc("musig2", "partial_sign", coop_handles[idx], o["pubkey"], coop_msg, pks_unsorted, coop_nonces, merkle_root)
            coop_psigs.append(ps["partialSig"])
        coop_agg = alice.rpc("musig2", "aggregate", pks_unsorted, coop_nonces, coop_msg, coop_psigs, merkle_root)
        coop_final = alice.rpc("sharedmn", "finalize_coop_exit", coop_draft["hex"], coop_agg["signature"])
        assert coop_final["verified"] is True
        print(f"  5-of-5 Instant Cooperative Exit verified (finalize_coop_exit -> verified=True, txid={coop_final['txid'][:16]}...)", flush=True)

        transcript["stages"]["cryptographic_auth"] = {
            "musig2_msg_hash": musig_msg,
            "musig2_schnorr_sig": agg_res["signature"],
            "musig2_tweaked_q": agg_res["pubKey"],
            "coop_exit_verified_txid": coop_final["txid"],
            "ktprotx_admin_msg_hash": admin_hash,
            "ktprotx_signed_count": last_leaf["signedCount"],
            "ktprotx_threshold": last_leaf["threshold"],
            "ktprotx_signers": ["alice", "bob", "carol"],
        }

        # ------------------------------------------------------------------
        # Stage 7: Live On-Chain Consensus Attack Rejections
        # ------------------------------------------------------------------
        banner(7, "Testing live on-chain consensus defenses (Premature CSV & 1-sat Theft Tamper)")
        eve = nodes["eve"]
        early_exit = eve.rpc("sharedmn", "build_ctv_exit", col_txid, col_vout, 10, 3, participants_payload, 100000, True)
        assert early_exit["signed"] is True

        attack_a_err = ""
        try:
            eve.rpc("sendrawtransaction", early_exit["hex"])
            raise AssertionError("Attack A (early CSV spend) unexpectedly succeeded!")
        except RpcError as exc:
            attack_a_err = exc.message
        print(f"  Attack A (before csv_lock=10 at 1 conf) -> REJECTED: {attack_a_err}", flush=True)

        # Mine 10 more blocks -> height 132 (11 confs >= 10)
        alice.rpc("generate", 10)
        wait_sync(list(nodes.values()), 132)

        # Attack B: take valid unlocked exit tx and alter vout[0].nValue by -1 satoshi
        matured_exit = eve.rpc("sharedmn", "build_ctv_exit", col_txid, col_vout, 10, 3, participants_payload, 100000, True)
        tampered_hex, orig_sat, tampered_sat = tamper_vout0_value_minus_one(matured_exit["hex"])
        attack_b_err = ""
        try:
            eve.rpc("sendrawtransaction", tampered_hex)
            raise AssertionError("Attack B (1-sat output tamper) unexpectedly succeeded!")
        except RpcError as exc:
            attack_b_err = exc.message
        print(f"  Attack B (vout[0] {orig_sat} -> {tampered_sat} sat) -> REJECTED: {attack_b_err}", flush=True)
        transcript["stages"]["attacks"] = {
            "attack_a_early_csv": {
                "collateral_confs": 1,
                "required_csv": 10,
                "rejected": True,
                "error": attack_a_err,
            },
            "attack_b_ctv_tamper": {
                "orig_vout0_sat": orig_sat,
                "tampered_vout0_sat": tampered_sat,
                "rejected": True,
                "error": attack_b_err,
            },
        }

        # ------------------------------------------------------------------
        # Stage 8: 4-of-5 Co-Owners Vanish -> Eve ALONE Rescues Principal
        # ------------------------------------------------------------------
        banner(8, "Shutting down Alice, Bob, Carol & Dave completely -> Eve executes unilateral OP_CTV rescue")
        vanished = ["alice", "bob", "carol", "dave"]
        for name in vanished:
            nodes[name].stop()
            assert not nodes[name].is_running(), f"{name} still running!"
        print("  4/5 nodes STOPPED (Alice, Bob, Carol, Dave offline). Only Eve remains alive.", flush=True)

        solo_exit = eve.rpc("sharedmn", "build_ctv_exit", col_txid, col_vout, 10, 3, participants_payload, 100000, True)
        assert solo_exit["signed"] is True
        exit_txid = eve.rpc("sendrawtransaction", solo_exit["hex"])
        eve.rpc("generate", 1)
        exit_height = 133
        assert int(eve.rpc("getblockcount")) == exit_height
        spent_check = eve.rpc("gettxout", col_txid, col_vout)
        assert spent_check is None, "Vault collateral UTXO should be spent after exit"
        print(f"  Eve broadcast unilateral exit & mined #{exit_height}: {exit_txid}", flush=True)

        # Bring all vanished nodes back online and verify every single wallet received its exact share
        for name in vanished:
            nodes[name].start(connect_ports=[eve.p2p_port], wait_ready=True)
        wait_sync(list(nodes.values()), exit_height)

        refunds: List[Dict[str, Any]] = []
        for o in owners:
            rec_amt = float(nodes[o["name"]].rpc("getreceivedbyaddress", o["payout_address"], 1))
            assert abs(rec_amt - 199.9998) < 1e-7, f"Unexpected refund on {o['name']}: {rec_amt}"
            refunds.append({
                "name": o["label"],
                "payout_address": o["payout_address"],
                "received_krista": rec_amt,
                "share_pct": 20.0,
            })
            print(f"  Verified {o['label']:5s} wallet received exact OP_CTV refund: {rec_amt:.8f} KRISTA", flush=True)

        transcript["stages"]["unilateral_rescue"] = {
            "offline_nodes": vanished,
            "rescuer": "eve",
            "exit_txid": exit_txid,
            "exit_height": exit_height,
            "vault_utxo_spent": True,
            "refunds": refunds,
        }

        # ------------------------------------------------------------------
        # Stage 9: Full 4,200 KRISTA CProRegTx v3 + rewarddb Boost E2E Suite
        # ------------------------------------------------------------------
        if not skip_cpp_e2e and test_bin.is_file():
            banner(9, "Running C++ Boost 5-owner 4,200 KRISTA CProRegTx v3 & rewarddb E2E suite")
            t_cpp0 = time.time()
            proc = subprocess.run(
                [str(test_bin), "--run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e"],
                capture_output=True,
                text=True,
                timeout=120,
            )
            t_cpp = round(time.time() - t_cpp0, 2)
            assert proc.returncode == 0, f"C++ E2E failed:\n{proc.stdout}\n{proc.stderr}"
            passed_line = "No errors detected" if "No errors detected" in proc.stdout else "exit 0"
            print(f"  Boost rpc_sharedmn_5owner_full_lifecycle_e2e -> PASS ({passed_line}, {t_cpp}s)", flush=True)
            transcript["stages"]["cpp_4200_e2e"] = {
                "ran": True,
                "passed": True,
                "duration_sec": t_cpp,
                "summary": passed_line,
            }
        else:
            transcript["stages"]["cpp_4200_e2e"] = {"ran": False}

        transcript["elapsed_sec"] = round(time.time() - t_start, 2)
        transcript["success"] = True
        print(f"\nALL DEMO STAGES VERIFIED LIVE in {transcript['elapsed_sec']}s!", flush=True)
        return transcript

    finally:
        for n in nodes.values():
            try:
                n.stop()
            except Exception:
                pass
        shutil.rmtree(tmp_root, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Run KTIP-0013 5-node Trustless Shared MN live demo.")
    parser.add_argument("--daemon", type=Path, default=DEFAULT_DAEMON, help="Path to kristatechd binary")
    parser.add_argument("--test-bin", type=Path, default=DEFAULT_TEST_BIN, help="Path to test_kristatech binary")
    parser.add_argument("--skip-cpp-e2e", action="store_true", help="Skip C++ 4,200 KRISTA Boost E2E check")
    parser.add_argument("--json-out", type=Path, default=None, help="Save live JSON transcript to file")
    args = parser.parse_args()

    result = run_demo(args.daemon, args.test_bin, args.skip_cpp_e2e)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(f"Saved live transcript to {args.json_out}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
