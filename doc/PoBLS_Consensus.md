# Proof of BLS (PoBLS) Consensus: Consensus & Incentive Structure

This document details the conceptual design, security analysis, production integration, and KTIP-0016 Model D (`45/35/20`) reward distribution of the **Proof of BLS (PoBLS)** consensus mechanism for the KristaTech (KRISTA) blockchain, aligned with **v2.6.0.0** (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) and the consolidated 3-epoch `UpgradeIndex` architecture (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`).

---

## 1. Introduction and Background

Traditional Proof of Work (PoW) consensus involves high energy consumption and hardware centralization. Meanwhile, standard Proof of Stake (PoS) can lead to a "rich get richer" structure where the wealthiest wallets dominate block production.

**Proof of BLS (PoBLS)** resolves these limitations by introducing a decentralized **cryptographic lottery** model where nodes participate by generating ephemeral cryptographic BLS keys for each block. This model eliminates the requirement for high computing power while ensuring fair block production opportunities for all active participants.

---

## 2. Step-by-Step Mechanism (Conceptual Design)

> [!NOTE]
> **Conceptual vs. Production Execution (`v2.6.0.0`):** Sections 2–4 present the initial conceptual design and threat analysis of standalone PoBLS. Section 5.4 documents the exact production C++ implementation (`src/adam/` modules [`adam_election.cpp`, `adam_puzzle.cpp`, `adam_registration.cpp`, `adam_cache.cpp`, `adam_pos_coord.cpp`], `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/masternode-payments.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`), where under permanent Block-1 `BASE_NETWORK` rules and `UPGRADE_MODELD` (`200`), KTDIP3 Masternodes (`4,200 KRISTA`) sign exclusively via their on-chain `blsPubKeyOperator` (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, empty `ecdsaSig`), non-MN miners (`250 KRISTA` Coin-Lock and `0 KRISTA` Free Entry) use deterministic `DeriveBLSFromCKey` keys authorized by `secp256k1` (`VerifyStrictDER` + fork-aware `PinBLSPubKey` tracking `blockHash` and active-chain predicate, plus mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` miner registration pinning), `ComputePoBLSTicket` hashes `SHA256D(blsPubKey || blsSig || nBlockHeight)` inside committee `ADAMSOL` solutions without exposing secret keys, and at $t \ge 45\text{s}$ `GetAdamFallbackCoordinatorCandidates` restricts PoBLS XOR fallback exclusively to Active Masternodes whenever $\ge 2$ Active MNs exist (miner fallback only when $< 2$ MNs exist) using cache-independent (`H-3`) unweighted XOR distance (`ComputePoBLSXORDistance`) with `ADAM_VRF_KEY_MATURITY = 100`-block priority (`RankValidatorsByPoBLSDistance`).

During each block cycle (e.g., every 30 seconds), the conceptual model executes the following steps:

### 2.1. Ticket Generation
1. Each active wallet/node $i$ generates a new ephemeral **BLS keypair** for the target block height ($H$):
   
   $$\text{BLS Keypair}_i = (sk_i, pk_i)$$
   
2. The node combines the private key ($sk$), public key ($pk$), and block height ($H$) to generate a hashed ticket:
   
   $$T_i = \text{Hash}(sk_i \parallel pk_i \parallel H)$$
   
3. To prove ownership of the private key without revealing it to the network, the node signs the previous block hash ($Hash$) using the ephemeral private key:
   
   $$\sigma_i = \text{Sign}_{sk_i}(Hash_{prev})$$
   
4. The node broadcasts a **PoBLS Participation Message** containing its public key ($pk$), signature ($\sigma$), and ticket hash ($T$) to the network.

### 2.2. Ticket Submission Window
* During a very short window at the beginning of the block slot (e.g., the first 5-10 seconds), all nodes submit their participation messages to active **LLMQ Quorum** (Long-Living Masternode Quorum) nodes.
* LLMQ members verify the signatures ($\sigma$ against $pk$) and compile a list of valid tickets.

### 2.3. Winner Selection
1. A **Target Hash** ($T_{target}$) is computed for the current block (derived from the previous block hash or the active VRF rolling seed).
2. The distance between each collected ticket and the target hash is computed using the XOR metric:
   
   $$D_i = |T_i \oplus T_{target}|$$
   
3. The node that generated the ticket with the **smallest distance** ($D$) wins the right to produce the block.
4. The LLMQ Quorum validates the winning ticket and confirms the winner with a threshold signature.

### 2.4. Block Production and Verification
* The winning node constructs the block, attaching its ticket details ($pk_i, \sigma_i$) to the coinbase transaction.
* Upon receiving the block, peers verify that the winner's ticket was indeed the closest to the target hash among those validated by the LLMQ, and append the block to the chain.

---

## 3. Security and Threat Analysis

### 3.1. Sybil Attacks and Mitigations
> [!WARNING]
> If submitting tickets were free, an attacker could launch thousands of cheap cloud instances to flood the network with tickets, pushing their probability of winning to near 100%.

**Mitigations:**
* **Masternode-based PoBLS**: Ticket submission is restricted to nodes holding active Masternode collateral (4,200 KRISTA). This attaches a high capital cost to Sybil attempts, making them economically unfeasible.
* **Stake-Weighted Distance**: Any wallet can submit a ticket, but the XOR distance is divided by the wallet's balance:
   
   $$D_{weighted} = \frac{D_i}{\text{Balance}}$$
   
   This gives larger balances a proportional advantage (forming a hybrid PoS/PoBLS model).

### 3.2. Nothing-at-Stake and Pre-computation Attacks
> [!CAUTION]
> Because nodes generate their private keys locally, a node could grind millions of BLS key pairs in search of the closest ticket, reverting PoBLS back to a PoW-like hardware race.

**Mitigation:**
* Ephemeral BLS keys must be derived deterministically from the node's long-term identity key ($sk_{node}$) and the previous block hash:
   
   $$pk_i = \text{DeriveKey}(sk_{node}, Hash_{prev})$$
   
   This guarantees each node has exactly one valid ticket per block height, making pre-computation grinding impossible.

---

## 4. Performance and Network Overhead

Broadcasting tickets from thousands of nodes every block would cause severe network congestion.
* **LLMQ Aggregation**: The network is divided topologically into LLMQs. Nodes send their tickets to local LLMQ members. The LLMQ filters and forwards only the top closest tickets to the rest of the network, reducing overhead.

---

## 5. Integration with ADAM Consensus (Hybrid ADAM + PoBLS)

Integrating PoBLS with KristaTech's core **ADAM (A Decentralized Approach Model)** cooperative consensus mechanism provides state-of-the-art security, strict role separation, and DDoS resistance.

### 5.1. Selection Layer as ADAM (Sybil Resistance & Strict 3-Tier Role Separation)
* Under **KTIP-0016 (`v2.6.0.0`, `UPGRADE_MODELD` at height `200`)**, KristaTech enforces strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`):
  * **Masternodes (`4,200 KRISTA`, KTDIP3):** Strictly excluded from the ADAM miner committee (`SelectAdamNodes` removes `masternodeKeys` from `minerPool`). Masternodes perform exclusively dynamic `2/3` BFT LLMQ signing, Passive MN selection, and PoBLS Coordinator duties.
  * **Coin-Lock Miners (`250 KRISTA` CLTV):** `100+` conf inputs, max `1` tx/block and `1` output/tx, allocated **`5` dedicated seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) in the `10`-seat ADAM miner committee.
  * **Free Entry Miners (`0 KRISTA`):** Permissionless adaptive `HashX11KVS` PoW (`15-19` bit Mainnet / `12-16` Testnet / `8-12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), allocated **`5` permanent seats** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) in the `10`-seat ADAM miner committee (with bidirectional spillover up to `10` seats).
* **PoBLS Integration:** Only the **`10` non-MN miners** elected by ADAM solve the block's cooperative PoW puzzles and submit BLS-bound `ADAMSOL` tickets (`ComputePoBLSTicket`), while Active KTDIP3 Masternodes govern Coordinator handover and BFT finality. This eliminates Sybil vulnerability across both the miner committee and coordinator set.

### 5.2. Coordinator Handover as PoBLS (DDoS & Censorship Protection)
* **Primary Coordinator (`t < 45s`):** `SelectAdamNodes` draws the primary Coordinator uniformly across matured Active Masternodes (`ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all Active MNs only if none are matured, or to miners only in cold-start when `0` Active MNs exist) via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`.
* **PoBLS XOR-Distance Fallback (`t >= 45s`):** Because an adversary could target a known primary Coordinator via DDoS, `GetAdamFallbackCoordinatorCandidates` triggers deterministic **PoBLS XOR-distance fallback rotation** at $t \ge 45\text{s}$ (`30s` slots). Whenever **`>= 2` Active Masternodes exist**, fallback candidates are **strictly Active Masternodes** (excluding the primary Coordinator); miner fallback occurs **only when `< 2` Active MNs exist**.
* **Committee Escalation & Threshold Relaxation (`60s -> 120s`):** At $t \ge 60\text{s}$, silent committee seats allow same-track standby substitution (`1` standby/track per `30s` slot). The committee signature threshold (`nAdamThresholdModelD = 5` on Mainnet & Regtest; `3` on Testnet) relaxes by `1` every `60s` starting at $t \ge 120\text{s}$ (`5 -> 4` at `120s`, `4 -> 3` at `180s`) down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`.

### 5.3. Integration Workflow

```mermaid
sequenceDiagram
    autonumber
    participant Network as Blockchain / Network
    participant ADAM as ADAM Layer (VRF Rolling Seed)
    participant Coord as MN Coordinator (Primary / 45s XOR Fallback)
    participant Miners as 10 Elected Miners (5 CL + 5 Free)
    participant LLMQ as LLMQ Quorum (5/9/11/15 MNs)

    Network->>ADAM: Block height H and VRF Rolling Seed
    Note over ADAM: MN-only Primary Coordinator via ADAM_MN_COORD_V6<br/>Excludes MNs from 10-seat Miner Committee (5 CL + 5 Free)
    ADAM->>Coord: Assign Primary MN Coordinator (or >= 45s XOR MN Fallback)
    ADAM->>Miners: Elect 10 non-MN miners (+ standby queue)

    Note over Miners: Solve 17-algo 3-perm PoW puzzles<br/>Sign BLS ADAMSOL tickets (threshold 5 down to 3 at 120s+)
    Miners->>Coord: Broadcast ADAMSOL solutions (ComputePoBLSTicket)

    Coord->>LLMQ: Propose v12 block + lag-1 KTLQ receipt (202+ MN / 201+ TN-RT) via qblockprop
    Note over LLMQ: Verify committee threshold, Coordinator VRF/sig,<br/>25s/15s anti-equivocation & 5s omission vetoes
    LLMQ-->>Coord: Return 2/3 BFT BLS12-381 shares (4/5..11/15)

    Note over Coord: Aggregate compact 0x02 vQuorumSig<br/>and commit rewarddb 45/35/20 credits
    Coord->>Network: Broadcast finalized v12 block
```

### 5.4. Production Consensus Implementation (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`)
In the production C++ codebase (`src/adam/adam_election.cpp`, `src/adam/adam_puzzle.cpp`, `src/adam/adam_registration.cpp`, `src/adam/adam_cache.cpp`, `src/adam/adam_pos_coord.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/masternode-payments.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/consensus/params.h`, `src/consensus/adam_state_machine.h`), the PoBLS + ADAM workflow operates under **`PROTOCOL_VERSION = 71013` / `MIN_PEER_PROTO_VERSION = 71012`** (`SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) with zero chain reset (`hashGenesisBlock`, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged):

* **Consolidated 3-Epoch `Consensus::UpgradeIndex` (`src/consensus/params.h`, `src/consensus/upgrades.cpp`):**
  1. `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`): Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`, `15-19` bit Mainnet / `12-16` Testnet / `8-12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), KTDIP3 Deterministic Masternodes (`protx`, `v3` multi-payee `1..5` payees $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), KTIP-0013 Trustless Shared Masternodes (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, Instant Coop Exit `COOP_EXIT_SEQUENCE = 0xfffffffd`, P2P `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`).
  2. `UPGRADE_MODELD` (`"ModelD"`, height **`200`** on Mainnet, Testnet, and Regtest): Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\to$ PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), Best-Kernel PoS scanning (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) & Unified Coordinator PoS Auction (`ThreadPoSCoordAuction`, `800 ms` default, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and `201+` on Testnet/Regtest (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`). Also `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) and `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest).
  3. `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`): Standard test/upgrade harness placeholder.
  *(Historical note: `v2.3.1.0` consolidated all retired legacy upgrade flags—such as `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`—into this 3-enum layout.)*

1. **MN-Only Primary Coordinator & `10`-Seat Non-MN Miner Election (`SelectAdamNodes` & `ElectDualTrackValidators` in `src/adam/adam_election.cpp`):**
   * Using the VRF rolling seed $\text{Seed}_H = \text{SHA256D}(\text{Seed}_{H-1} \parallel \text{blsPubKey}_{H-1} \parallel \text{blsSig}_{H-1})$ (`ComputeNextAdamSeed`), `SelectAdamNodes` isolates `masternodeKeys` from `minerPool` so MNs never enter the miner committee.
   * **Primary Coordinator (`ADAM_MN_COORD_V6`):** When `!masternodeKeys.empty()`, `SelectAdamNodes` builds `maturedMns` enforcing **`ADAM_VRF_KEY_MATURITY = 100` blocks** (also enforced by `consensus.nProUpRegCooldownBlocks = 100` between `ProUpRegTx` operator BLS rotations, `bad-proupreg-cooldown`) and falls back to `allMns` only if none are matured. It draws the Primary Coordinator **uniformly** over `drawMns` using $\text{SHA256D}(\text{Seed}_H \parallel \text{"ADAM\_MN\_COORD\_V6"}) \bmod |\text{drawMns}|$. Cold-start miner fallback (preferring matured Coin-Lock $\to$ Coin-Lock $\to$ Bootstrap $\to$ ranked miners) triggers only when `0` Active Masternodes exist.
   * **`10`-Seat Miner Committee (`ADAM_MODELD_MINERS_COUNT = 10`):** Candidates in `minerPool` are deterministically ranked via $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ and allocated into **`5` Coin-Lock seats (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx)** + **`5` Free Entry seats (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `0 KRISTA` adaptive `HashX11KVS` / Bootstrap)** with **bidirectional spillover** up to `10` seats (`ElectDualTrackValidators`; Regtest retains `20` deterministic keys in `GetAdamMinerPool`). Non-zero `MatchPoWLockRegistration` outputs (`10 KRISTA` PoW-Lock, deprecated) are rejected unconditionally with `"bad-txns-powlock-deprecated"` across consensus, mempool, miner, RPC, and Qt.
   * **Liveness State Machine & Threshold (`src/consensus/adam_state_machine.h`, `src/consensus/params.h`):** Base committee solution threshold is **`nAdamThresholdModelD = 5`** (Mainnet & Regtest; **`3`** on Testnet). Liveness timers escalate strictly: `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` (`30s` XOR rotation slots) $<$ `COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`30s` same-track standby slots via `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`) $<$ `THRESHOLD_RELAXATION_TIMEOUT_SECS = 120` (`GetAdamEffectiveThreshold` relaxes by `1` every `60s` [`THRESHOLD_RELAXATION_SLOT_SECS = 60`] down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**).
2. **10-Domain Separated BLS12-381 Keys, Strict DER, Fork-Aware `PinBLSPubKey` & Block-1 Registration Pinning (`SignBLSOperatorOnly`, `GetBLSDomainTag`, `VerifyStrictDER` & `ComputePoBLSTicket`):**
   * Active from Block 1 under `BASE_NETWORK`, BLS12-381 signatures enforce 10 distinct DSTs (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `LLMQ_BLOCK`, `LLMQ_TREASURY`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `PROTX_POP` / `blsPoP`) preventing cross-protocol signature replay.
   * Registered KTDIP3 Masternodes sign exclusively via their on-chain operator key `blsPubKeyOperator` (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, strictly requiring empty `ecdsaSig` and failing closed on banned/revoked MN state).
   * All Coin-Lock (`250 KRISTA`) and Free Entry (`0 KRISTA`) miner registrations MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`CheckRegistrationBlsBinding`: `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`). Free Entry `0 KRISTA` PoW preimages (`"KRZC"` / `"SYBILV4"`) bind `Hash(challenge || blsPubKey)` under `HashX11KVS` (`15-19` bit Mainnet, `12-16` Testnet, `8-12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150) and persist in LevelDB `"adamregcache_v5"`. Non-MN miners derive deterministic BLS12-381 keys via `DeriveBLSFromCKey` / `DeriveBLSFromSeed` (`blst`) authorized by strict-DER/low-S `secp256k1` (`VerifyStrictDER` / `SignBLSWithECDSAFallback`) and pinned via fork-aware `PinBLSPubKey` (`PinnedBLSEntry` + `MakeActiveChainPinPredicate`), computing `ADAMSOL` tickets $T_i = \text{SHA256D}(pk_i \parallel \sigma_i \parallel H)$.
3. **Deterministic XOR Metric Distance Fallback Ranking (`GetAdamFallbackCoordinatorCandidates`, `ComputePoBLSXORDistance`, `RankValidatorsByPoBLSDistance`, `GetAdamFallbackCoordinatorForSlot`):**
   * When $t \ge 45\text{s}$, `GetAdamFallbackCoordinatorCandidates` restricts fallback candidates exclusively to **Active Masternodes** (excluding `primaryCoordinator`) whenever **`>= 2` Active Masternodes** exist; miner fallback is permitted only when `< 2` Active Masternodes exist.
   * Against the block target $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \parallel H)$, `RankValidatorsByPoBLSDistance` computes each candidate's deterministic ticket $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i \parallel H)$ and unweighted XOR distance $D_i = |T_i \oplus T_{\text{target}}|$ on $(\lbrace 0, 1 \rbrace^{256}, \oplus)$, strictly ignoring local `mapSolutions` caches (`H-3` cache independence) so all honest nodes compute bit-identical fallback slots, while prioritizing VRF-matured keys (`ADAM_VRF_KEY_MATURITY = 100` blocks) ahead of unmatured keys before sorting by ascending XOR distance. Slots rotate every `30s` with a `5s` overlap grace for `prevFallbackOut` across boundaries.
4. **Dynamic Active-MN-Scaled `2/3` BFT LLMQ, Bootstrap Cap, Anti-Equivocation, Compact Signatures & Lag-1 `"KTLQ"` Receipt (`src/llmq.cpp`, `src/net_processing.cpp`):**
   * Under `BASE_NETWORK` + `UPGRADE_MODELD` (with lag-1 `"KTLQ"` active at `202+` Mainnet / `201+` TN-RT (`IsModelDActive(nHeight - 1)`), the Masternode quorum dynamically scales $N \in \lbrace 5, 9, 11, 15 \rbrace$ (at `<25`, `>=25`, `>=50`, `>=100` active MNs) with **`T = floor(2N/3) + 1 in {4, 7, 8, 11}`** via `llmq::GetQuorumThreshold(N)` (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`; `H-7`), while during early-MN ramp-in when $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$, LLMQ reward share scales as $35\% \cdot \max(1, M) / 25$ and the unused fraction shifts 1:1 to ADAM miners.
   * **Bootstrap Fallback (`< 5` MNs):** When `< 5` verified Active Masternodes exist, all `1..4` real Active MNs stay guaranteed in the quorum and remaining slots are filled with **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** (at most 2 Coin-Lock candidates first, then Bootstrap/Zero-Coin, then overflow Coin-Lock).
   * Enforces **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`**, **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`**, and **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** (`ComputeQuorumProposalSlot`, `AllowQuorumSignature`, `rejectedBlocks`), intersects valid `pindexPrev` KTDIP3 Masternodes with the pre-seed `evodb` snapshot at `seedHeight - 1` (`C-2`), packs BLS12-381 shares into flat 99-byte `O(1)` `FORMAT_COMPACT_AGG_BLS = 0x02` certificates (`FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback), embeds the lag-1 `"KTLQ"` `OP_RETURN` receipt for `prevBlock` (`202+` Mainnet / `201+` TN-RT), and enforces `qblockprop` `5s` primary miner solution & `5s` `H-1` LLMQ signer omission vetoes (`nBlockTimeDiff < 90s`).
5. **On-Chain Deterministic PoSe Scoring (`src/evo/deterministicmns.cpp`):**
   * Verified lag-1 `"KTLQ"` LLMQ signers (`vVerifiedLlmqSigners`) and the active signing PoBLS Coordinator (`signingCoordKey`) each earn **`-5` deterministic PoSe recovery**.
   * A missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty**.
   * LLMQ non-signers accrue **`0` PoSe penalty** (they automatically forfeit their unearned `35% / N` signer-only share). Revive cooldown is `nPoseReviveCooldownBlocks = 120` on Mainnet (`12` on Testnet/Regtest).

### 5.5. Starting Difficulty and Bootstrap Spacing
* To ensure stable block times (~30 seconds) and unified chain state propagation from genesis, `consensus.powLimit` is set to `~UINT256_ZERO >> 20` on Mainnet and Testnet. This is exactly `1/2^20` (equivalent to genesis `nBits = 0x1e0ffff0`).
* Hardening the starting target prevents the first 199 blocks from being mined instantly, ensuring P2P connections are established, and preventing split forks during genesis bootstrapping before `UPGRADE_MODELD` activates at height `200`.

---

## 6. Reward Distribution and Incentives under PoBLS

Three historical conceptual baseline models (originally illustrated on an `11`-validator committee) frame the design evolution leading to KristaTech's active **v2.6.0.0 KTIP-0016 Model D (`45/35/20`)** production architecture (`UPGRADE_MODELD = 200` on Mainnet, Testnet, and Regtest; lag-1 `"KTLQ"` at `202+` Mainnet / `201+` TN-RT):

### Model A: Winner-Takes-All (Historical Conceptual Baseline)
* **Logic:** The single validator who wins the PoBLS ticket lottery (having the closest XOR distance to the target hash) receives the entire 40% validator allocation and all transaction fees for that block.
* **Distribution Splits:**
  * **Masternode Share (60%):** Paid to the next Masternode in the global queue.
  * **Winning Validator Share (40%):** Paid to the single wallet that won the lottery and produced the block.
* **Evaluation:**
  * **Pros:** Simplest model to implement. Requires no extra coinbase outputs.
  * **Cons:** Since only 1 of the 11 conceptual validators receives the reward, the resources spent by the other 10 validators in that round are not compensated. This leads to high variance in earnings.

### Model B: Cooperative Reward Sharing (Historical Conceptual Baseline)
* **Logic:** To align fully with ADAM's "cooperative consensus" philosophy, the validator allocation is shared among all elected validators who submit tickets, ensuring active participation is continuously rewarded.
* **Distribution Splits:**
  * **Masternode Share (60%):** Paid to the next Masternode in the global queue.
  * **Winning Validator Share (30%):** Paid to the validator that won the lottery and produced the block (lion's share + transaction fees).
  * **Participant Validator Share (10%):** Shared equally among the other 10 validators who submitted valid tickets but did not win (each receives ~1.00% of the block reward).
* **Evaluation:**
  * **Pros:** Maximizes network security by discouraging offline state for elected validators; they are rewarded as long as they submit valid tickets, even if they don't win. Reduces variance in earnings.
  * **Cons:** Requires creating 12 different outputs in the coinbase transaction (1 MN + 11 validators), slightly increasing transaction size.

### Model C: Quorum (LLMQ) Incentivization (Historical Conceptual Baseline)
* **Logic:** A small portion is paid to the active LLMQ quorum members who collect, verify, and validate the winner via threshold signature, rewarding them for securing the network.
* **Distribution Splits:**
  * **Masternode Share (50%):** Paid to the next Masternode in the global queue.
  * **LLMQ Quorum Share (10%):** Distributed equally among the active LLMQ members executing the ticket collection and verification for that block.
  * **Winning Validator Share (40%):** Paid to the winning validator.
* **Evaluation:**
  * **Pros:** Directly rewards masternodes for active quorum duties instead of just remaining passive.
  * **Cons:** Since quorum members are already masternodes and participate in the 50%-60% pool, it might create a perception of double rewards.

### KTIP-0016 Model D: `45/35/20` Role-Separated Cooperative Hybrid Model (Active Production Model)
* **Logic:** Enforces strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`): Active Masternodes (`4,200 KRISTA`) are dedicated exclusively to LLMQ signing, Passive MN selection, and PoBLS Coordinator duties, while the **`10`-seat ADAM cooperative miner committee (`5 Coin-Lock + 5 Free Entry`)** belongs strictly to non-MN miners. Deferred payouts settle deterministically via the **KTIP-0015 `rewarddb` Accrued Reward Ledger** (active from Block `1`).
* **Distribution Splits (Out of `100%` Distributable Net Pool `nBlockVal` = `93.0%` of Gross Subsidy after the `7.0%` stateless `240`-block epoch Base Treasury; Period 0 Gross = `17.00 KRISTA` $\to$ Net = `15.81000000 KRISTA`, `-2.15%` decay every `259,200` blocks, `2,880` blocks/day):**
  * **Masternode Infrastructure (`45.00%` = `7.11450000 KRISTA`/block in Period 0, accrued in `rewarddb`):**
    * **Passive MN Share (`10.00%`, `1.58100000 KRISTA`/block, `4,553.28 KRISTA`/day):** Awarded to an Active Masternode deterministically selected via `seed.GetUint64(0) % vActiveMns.size()` (`GetModelDPassiveMasternodePayee`), routed via `AppendDip3OrDirectPayment` (honoring `nOperatorReward` bps split), and accrued in `rewarddb`.
    * **Signer-Only LLMQ Quorum Share (`35.00%` steady state for $M \ge 25$, `5.53350000 KRISTA`/block, `15,936.48 KRISTA`/day):** Divided across $N \in \{5, 9, 11, 15\}$ quorum slots (**`35% / N` per `"KTLQ"` signer**; during early-MN ramp-in when $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$, LLMQ share scales as $35\% \cdot \max(1, M) / 25$ and shifts the unused fraction 1:1 to ADAM miners) and credited with a **1-block lag strictly to verified signers of `prevBlock` via the `"KTLQ"` receipt** (`IsLlmqReceiptRequired`, active at **`202+` Mainnet** [`nPrevHeight > nAdamQuorumEnforcementHeight = 200`] and `201+` TN/RT). Verified `"KTLQ"` signers and the active signing Coordinator receive `-5` PoSe recovery, a missed primary Coordinator replaced on-chain accrues `+5` PoSe, and LLMQ non-signers accrue `0` PoSe (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest). Unsigned LLMQ slots forfeit **`50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury (`rewarddb`)**.
  * **ADAM Miner Committee (`35.00%` = `5.53350000 KRISTA`/block, `15,936.48 KRISTA`/day, accrued in `rewarddb`):**
    * Divided **equally across the `10` non-MN committee seats** (`35% / 10 = 3.50%` = **`0.55335000 KRISTA` per solved seat** in Period 0, with `0` remainder when all `10/10` seats solve): **`5` Coin-Lock seats (`17.50%` = `2.76675000 KRISTA`/block)** + **`5` Free Entry seats (`17.50%` = `2.76675000 KRISTA`/block)** with bidirectional spillover up to `10` seats. Unsolved/empty seats receive `0%`, and unclaimed slots split **`50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury (`rewarddb`)**.
  * **Block Producer / Coordinator Symmetry (`20.00%` = `3.16200000 KRISTA`/block + `100%` of `nFees`):**
    * **PoW Blocks:** **`20.00%`** (`3.16200000 KRISTA` + `100%` of `nFees`) paid **immediately in `vout[0]`** to the signing PoBLS Coordinator (folding any matching scheduled `rewarddb` flush).
    * **PoS Blocks:** Splits symmetrically into **`17.00%` Staker (`2.68770000 KRISTA` + `100%` of PoS `nFees`, immediate coinstake)** + **`3.00%` PoS Signing Coordinator (`0.47430000 KRISTA`, accrued in `rewarddb`)**.
  * **KTIP-0015 `rewarddb` Settlement Rules:**
    * Flushes automatically in **1-block-lag FIFO** order at threshold **`4.20000000 KRISTA`** in Period 0 (`max(0.01 KRISTA, GetBlockValue * 21 / 85)`), or upon **`2,880`-block (`24h`) inactivity** if balance $\ge 0.0001$ KRISTA (`10,000` satoshis), capped at **`16` flushes/block**; sub-dust balances inactive for **`259,200` blocks (`90d`)** are pruned to `OP_RETURN <"KTBRN">` Burn.
* **Evaluation:**
  * **Pros:** Completely eliminates role overlap and coinbase UTXO bloat—uniting `45%` Masternode security (`35%` active signer-only LLMQ + `10%` passive), `35%` `10`-seat non-MN cooperative mining (`5` Coin-Lock + `5` Free), and `20%` PoW/PoS block production under clean `rewarddb` batching.
  * **Cons:** Requires deterministic maintenance of `rewarddb` alongside `evodb` and introduces threshold/`24h` settlement latency for sub-`4.20 KRISTA` balances.

### 6.1. Activation Timing and Network Phases

Under **v2.6.0.0** (`develop`), the consolidated 3-epoch `Consensus::UpgradeIndex` activates Model D and PoBLS uniformly across all networks (augmented by height-gated emergency stall liveness at Mainnet `12165`, LLMQ mid-epoch turnover fallback at Mainnet `16600`, Security Audit Waves 1–3, `rewarddb` startup crash recovery, and KTIP-0013 P2P marketplace `shmnjoin`/`shmnocancel` `71013` + wallet reliability):
* **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Base network + permanent Block-1 rules (`nHeight >= 1` on Mainnet, Testnet, and Regtest: SegWit/Taproot, UTXO Hygiene + `240`-block epoch base treasury, Adaptive Registration PoW `HashX11KVS`, KTDIP3 Deterministic Masternodes, KTIP-0013 Trustless Shared Masternodes `OP_CTV` + `MuSig2` + `shmnoffer` `71011` / `shmnjoin` & `shmnocancel` `71013`, and KTIP-0015 `rewarddb`).
* **`UPGRADE_MODELD` (`"ModelD"`, height `200`)**: Activates at block height **`200`** on **Mainnet, Testnet, and Regtest** (`nAdamQuorumEnforcementHeight = 200` Mainnet; `nTreasuryGovernanceStartHeight = 200` Mainnet/Testnet). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight`) and **`201+` on Testnet/Regtest** (`UPGRADE_MODELD + 1` via `IsModelDActive(nHeight - 1)`).
* **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standard test/upgrade harness placeholder.

The lifecycle phases are structured as follows:

1. **Classic PoW Bootstrap Phase (`Blocks 2 - 199`)**:
   * **Mainnet, Testnet & Regtest**: `0%` passive MN / `0%` LLMQ prior to block `200`: `100%` Classic PoW Miner net pool (after `7%` Base Treasury accumulated for `240`-block epochs) while initial coinbase UTXOs, KTDIP3 Masternodes, and `250 KRISTA` Coin-Lock / `0 KRISTA` Free Entry registrations populate. `BASE_NETWORK` Block-1 rules (`rewarddb`, `OP_RETURN <"KTBRN">`, Adaptive PoW, SegWit/Taproot, KTDIP3) are already active. *(Historical note: prior to v2.3.0.0 consolidation, Regtest used an intermediate pre-200 split and `UPGRADE_POMBL = 300`; since v2.3.1.0 all networks unify cleanly at `UPGRADE_MODELD = 200`.)*
2. **Unified Model D + PoBLS & Lag-1 `"KTLQ"` Activation (`Block 200` / `201+`–`202+`)**:
   * **Block `200` (`UPGRADE_MODELD`)**: Enforces Version 12 blocks, `10`-seat non-MN ADAM cooperative mining (`5` Coin-Lock + `5` Free Entry, threshold `5` Mainnet/Regtest [`3` Testnet] relaxing `1` every `60s` after `120s` to `3`), MN-only primary Coordinator (`ADAM_MN_COORD_V6`) + `45s` XOR fallback over Active MNs (`>= 2` MNs), `2/3` BFT LLMQ quorum signatures (`4-of-5..11-of-15`), `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, and KTIP-0016 **`45/35/20`** reward accounting in `rewarddb`.
   * **Block `202+` Mainnet / `201+` Testnet & Regtest**: Activates mandatory lag-1 `"KTLQ"` receipts, restricting the `35%` LLMQ pool (scaled by $\max(1, M)/25$ during `M < 25` ramp-in) strictly to verified `prevBlock` signers and activating deterministic `-5`/`+5`/`0` on-chain PoSe scoring.
3. **PoS / Live PoL Activation (`Block 602+` on Mainnet)**:
   * Because Stake Min Depth v2 (`600` confirmations Mainnet, `30` Testnet, `2` Regtest) is absorbed into `UPGRADE_MODELD`, PoS + live self-renewing `PoL (1x-3x)` staking goes live on Mainnet once Block 2's first coinbase matures to `600` confirmations (`#602+`), sharing the block `20%` producer allocation symmetrically (`17% + nFees` Staker / `3%` Coordinator via `rewarddb`). Under `v2.4.0.0`, stakers scan up to `STAKE_SCAN_BATCH_SIZE = 256` UTXOs (`MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) and compete via `ThreadPoSCoordAuction` (`800 ms` auction window, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`).

---

## 7. Position and Rewards of Miners (PoW) and Stakers (PoS)

KristaTech (KRISTA) is a dual network. Reward distribution under KTIP-0016 Model D (`45/35/20`) adapts symmetrically to the block type.

> [!IMPORTANT]
> **PoW Never Ends:** Staking blocks do not replace or terminate PoW mining. Even though blocks are categorized as either PoW blocks (proposed by the Coordinator after cooperative mining) or PoS blocks (proposed by stakers), both types run the full `10`-seat ADAM Proof-of-Work cooperative mining validation loop (`17`-algorithm `3`-permutation puzzles) and LLMQ BFT double-signing. Single-signature blocks (temporary or permanent) are strictly prohibited.

### 7.1. Division of PoW and PoS Blocks
Each block in the network after `UPGRADE_MODELD` (and Stake Min Depth v2 maturity) is either a **PoW block** (finalized by the PoBLS Coordinator) or a **PoS block** (staked by a wallet and co-signed by the PoBLS Coordinator).

### 7.2. PoW Blocks Reward Distribution (`KTIP-0016 45/35/20`)
Under `UPGRADE_MODELD`, PoW blocks distribute the net block reward (`93%` of Gross Subsidy after the `7%` `240`-block epoch Base Treasury; Period 0: `15.81000000 KRISTA`/block, plus `100%` of PoW transaction fees) as follows:
* **Masternode Infrastructure (`45.00%` = `7.11450000 KRISTA`, via `rewarddb`):** **`10.00%`** (`1.58100000 KRISTA`/block, `4,553.28 KRISTA`/day) to the deterministic Passive MN winner; **`35.00%`** (`5.53350000 KRISTA`/block, `15,936.48 KRISTA`/day) split equally across active LLMQ quorum slots (`35% / N`, $N \in \{5, 9, 11, 15\}$) strictly for **previous block `"KTLQ"` signers** (1-block lag; unsigned shares split `50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury in `rewarddb`).
* **ADAM Miner Committee (`35.00%` = `5.53350000 KRISTA`, via `rewarddb`):** Divided **equally** (`3.50%` = **`0.55335000 KRISTA` per solved seat** in Period 0, `15,936.48 KRISTA`/day) across the **`10` non-MN seats** (`5` Coin-Lock [`17.50%`] + `5` Free Entry [`17.50%`], with bidirectional spillover up to `10` seats); unsolved seats receive `0%`, and unclaimed shares split `50%` immediate Burn + `50%` Accrued Treasury in `rewarddb`.
* **PoW Block Producer / PoBLS Coordinator (`20.00%` = `3.16200000 KRISTA` + `100%` of `nFees`):** Paid **immediately in `vout[0]`** to the signing PoBLS Coordinator (folding any matching scheduled `rewarddb` flush).

### 7.3. PoS Blocks Reward Distribution (`KTIP-0016 45/35/20`)
When a block is staked via PoS + live self-renewing `PoL (1x-3x)` (`#602+` Mainnet; `STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `ThreadPoSCoordAuction` `800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), rewards balance staker security, PoBLS coordination, LLMQ finality, and ADAM PoW miners:
* **Masternode Infrastructure (`45.00%` = `7.11450000 KRISTA`, via `rewarddb`):** **`10.00%`** (`1.58100000 KRISTA`) to the Passive MN winner, **`35.00%`** (`5.53350000 KRISTA`) to verified `prevBlock` `"KTLQ"` LLMQ signers (`35% / N`).
* **ADAM Miner Committee (`35.00%` = `5.53350000 KRISTA`, via `rewarddb`):** Divided **equally** (`3.50%` = `0.55335000 KRISTA` per solved seat) across the **`10` non-MN miner seats** (`5` Coin-Lock + `5` Free Entry) that solved the PoW puzzles for the block.
* **PoS Staker & PoBLS Coordinator (`20.00%` = `3.16200000 KRISTA` + `100%` of `nFees`):** **`17.00%`** (`2.68770000 KRISTA` + **`100%` of PoS transaction fees `nFees`**) paid **immediately** in the coinstake to the PoS Staker, and **`3.00%`** (`0.47430000 KRISTA`) credited to the signing **PoBLS Coordinator via `rewarddb`**.
