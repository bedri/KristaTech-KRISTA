# Single IP Multi-Masternode Logic and Configuration

In KristaTech (**v2.6.0.0**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), it is possible to run multiple `4,200 KRISTA` KTDIP3 masternodes (including both single-owner `CProRegTx v2` and KTIP-0013 trustless Shared Masternode `CProRegTx v3` identities) on a single physical server (and a single IPv4 address). This document explains the architecture and configuration guidelines of this multi-masternode setup.

---

## 1. Architectural Logic

In the traditional Dash/PIVX masternode structure, each masternode requires a unique IP address and a separate wallet daemon process. This structure leads to high RAM/CPU usage on the VPS and additional IP leasing costs.

The **DECENOMY** core, which KristaTech is based on, natively supports running **multiple masternodes** simultaneously under a single `kristatechd` daemon process (Multi-Masternode).

### Core Principles:
1. **Single Process, Single Port:** There is only a single `kristatechd` daemon process running on the default port (`27999`) on each server.
2. **Multiple Identities (`v2` & Shared `v3`):** This single process loads all masternode private keys defined in `~/.kristatech/activemasternode.conf`. It manages deterministic KTDIP3 status (for both standard single-owner `CProRegTx v2` and KTIP-0013 Shared Masternode `CProRegTx v3` multi-payee nodes sharing the same `activemasternode.conf` hot node), dynamic BFT LLMQ quorum signing (`QUORUMSIGSHARE`), and PoBLS Coordinator block proposals (`PROPOSEBLOCK`) independently for each configured key (legacy P2P `mnb`/`mnp` heartbeat pings are retired).
3. **Network Validation:** The controller wallet (cold wallet) locks and broadcasts a separate 4200 KRISTA collateral transaction for each masternode. Although all nodes share the same IP:27999 address, the network recognizes them as distinct nodes because each masternode has a unique private key and TxID (`Rule 8`).
4. **Strict Role Separation & Hot/Cold Signing Isolation (KTDIP3 + KTIP-0016):** Under `BASE_NETWORK` permanent Block-1 rules (KTDIP3 active from Block `#1` on Mainnet, Testnet & Regtest; protocol `71013`, min `71012`) and `UPGRADE_MODELD` (Block `200`), all `4,200 KRISTA` Masternodes are **strictly excluded** from the `10`-seat ADAM miner committee (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`; from `nAdamQuorumResilienceHeight = 16600` Mainnet [`1` Testnet/Regtest], inactive/PoSe-banned MN owner keys are also excluded in `GetAdamMinerPoolSnapshot`) and participate exclusively in dynamic `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, lag-1 `"KTLQ"` receipt at **`202+` Mainnet** / `201+` Testnet & Regtest) LLMQ BFT signing (up to `35%` net pool signer-only, scaling `M/25` for `M < 25`), the Passive MN queue (`10%`), and PoBLS Coordinator duties (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` when `>= 2` MNs exist; `3%` PoS Coordinator share). The controller wallet stores local drafts, aliases, and encrypted operator keys inside `wallet.dat` (`mnmeta`, replacing the retired `masternode.conf`), and via 1-click GUI **Start** or `protx register` only broadcasts on-chain `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` transactions — never signing LLMQ quorum shares or coordinator messages. The VPS Hot Node (`masternode=1` + `activemasternode.conf`) authenticates strictly via its pure operator BLS key (`blsPubKeyOperator` with empty `ecdsaSig` via `SignBLSOperatorOnly`), keeping operator keys cleanly separated from owner collateral and `scriptPayout` / `scriptOperatorPayout` addresses (`AppendDip3OrDirectPayment`).
5. **KTIP-0015 `rewarddb` Payouts & On-Chain PoSe Fairness:** Active from Block `1` (`BASE_NETWORK`), all Passive MN (`10%`), LLMQ Signer (`35%`), and PoS Coordinator (`3%`) rewards accrue deterministically in `rewarddb` and flush automatically on-chain in 1-block-lag FIFO order (max `16` flushes/block) once a payout address reaches **`4.20000000 KRISTA`** in Period 0 (`max(0.01, GetBlockValue * 21 / 85)`) or after `2,880` blocks (`24h`) of inactivity (`>= 0.0001 KRISTA`; monitor via `getwalletaccruedrewards` / `getaccruedreward "<address>"`). On-chain PoSe scoring per identity grants **`-5`** recovery for verified `"KTLQ"` signers and the active signing Coordinator, **`+5`** penalty **ONLY** for a missed primary Coordinator replaced on-chain, and **`0`** penalty for LLMQ non-signers (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest for `ProUpServTx` revival; `nProUpRegCooldownBlocks = 100` for `ProUpRegTx` key rotation).

---

## 2. Controller Storage (`wallet.dat`) & Hot Configuration Files

### A. Cold Wallet (Controller / Host) — Inside `wallet.dat` (`mnmeta` + `protx`)
Cold controller metadata (aliases, `IP:port`, 15-confirmation pending drafts, and encrypted operator keys) is stored natively inside encrypted `wallet.dat` (`mnmeta` records). No manual `masternode.conf` editing is needed (existing `masternode.conf` files are automatically migrated once into `wallet.dat` and archived as `masternode.conf.migrated` with `0600` permissions and plaintext WIF keys redacted as `***REDACTED***`):

```bash
# Generate Hot operator BLS keypair & Proof-of-Possession (blsPoP required for ProRegTx v2 from Height 1 under BASE_NETWORK):
# protx bls_generate  -> {"secret": "...", "public": "<MN1_BLS_PUB>", "pop": "<MN1_BLS_POP>"}
# Register multiple nodes sharing one VPS IP directly on-chain:
# - GUI Wizard Step 3: paste <MN1_BLS_PUB>:<MN1_BLS_POP> into Operator BLS Public Key
# - CLI/RPC: pass <MN1_BLS_PUB> as arg 5 and <MN1_BLS_POP> as arg 9 (optional if operator key is local in wallet.dat)
protx register <MN1_TXID> 1 203.0.113.10:27999 <MN1_OWNER_ADDR> <MN1_BLS_PUB> <MN1_VOTE_ADDR> 0 <MN1_PAYOUT_ADDR> <MN1_BLS_POP>
protx set_alias <MN1_TXID>:1 mn1_203
protx wallet_list
```

*Note that different aliases may share the same IP and default port (`Rule 8`).*

### B. Hot Node (VPS Server) - `activemasternode.conf`
In the VPS data directory (`~/.kristatech/activemasternode.conf`), list all masternode private keys associated with that host:

```text
# Format: alias activemasternodeprivkey [bls_privkey_hex]
# (If bls_privkey_hex is omitted, KristaTech Core deterministically derives the BLS12-381 key from activemasternodeprivkey via BLST_KeyGen.)
mn1_203 <MN1_PRIVKEY_WIF> <MN1_BLS_PRIVKEY_HEX>
mn2_203 <MN2_PRIVKEY_WIF> <MN2_BLS_PRIVKEY_HEX>
mn3_203 <MN3_PRIVKEY_WIF> <MN3_BLS_PRIVKEY_HEX>
```

### C. Hot Node (VPS Server) - `kristatech.conf`
In the VPS data directory (`~/.kristatech/kristatech.conf`), enable multi-masternode mode without embedding any masternode private key:

```ini
masternode=1
listen=1
txindex=1
server=1
daemon=1
v2transport=1
```

> [!IMPORTANT]
> **Never** write `masternodeprivkey=...` or `masternodeaddr=...` inside the Hot Node's `kristatech.conf`. All active masternode private keys on the VPS must reside exclusively in `activemasternode.conf` (`0600` permissions), while `kristatech.conf` only sets `masternode=1`.

---

## 3. Advantages

1. **Low Resource Footprint:** Since a single `kristatechd` process runs on the VPS instead of multiple daemons, server memory (RAM) and CPU consumption are kept to a minimum.
2. **IP Address Savings:** Multiple masternodes can be run using a single IPv4 address without needing to lease additional IP addresses.
3. **No Port Conflicts:** All masternodes listen on the network's default `27999` port as required by the consensus protocol.
4. **Simple Network Management:** No extra network configuration (bind settings, virtual interfaces, alias IPs) is required on the server side.
