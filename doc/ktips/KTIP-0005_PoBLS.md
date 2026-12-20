```
KTIP: 0005
Title: PoBLS (Proof of BLS) Hybrid ECDSA/BLS12-381 Signature Consensus
Author: KristaTech Core Developers
Status: Active
Type: Standard Track (Consensus)
Created: 2026-06-16
```

> [!NOTE]
> **Updated by [KTIP-0015](./KTIP-0015_Reward_Ledger.md) & [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** Historical `UPGRADE_DIP3` and `UPGRADE_HARDENING_V4` flags were removed as separate `UpgradeIndex` entries in the 3-enum consolidation (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`): KTDIP3 deterministic Masternodes (BLS12-381 `protx`) and Block-1 Free Entry BLS+PoP pinning run permanently from Block `1` under **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`), while v12 PoBLS coordinator signing and `2/3` BFT LLMQ aggregation (`floor(2N/3)+1`: `4-of-5`..`11-of-15`) activate at **`UPGRADE_MODELD`** (`200` on all networks, lag-1 `"KTLQ"` enforced at `202+` on Mainnet where `nAdamQuorumEnforcementHeight = 200`, vs. `201+` on Testnet/Regtest). Under **3-tier role separation**, `10 KRISTA PoW-Lock` is deprecated (`bad-txns-powlock-deprecated`), leaving `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on `Coin-Lock` (`250 KRISTA`) and `Free Entry` (`0 KRISTA`) miners in the **`10`-seat** (`5 + 5`) committee (`35%` net pool at `M >= 25`, scaling up cleanly when active KTDIP3 Masternodes `M < 25` via the `35% * max(1, M) / 25` early-MN LLMQ ramp-in that shifts unused LLMQ share `1:1` into the ADAM miner pool), while Active Masternodes (`4,200 KRISTA`, cap `150`) exclusively handle LLMQ (`up to 35%`), Passive MN (`10%`), and PoBLS Coordinator election (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` across Active MNs when `>= 2` MNs exist, `3%` PoS Coordinator share), all settled via `rewarddb` (`KTIP-0015`) under the **`45 / 35 / 20`** split.

## Abstract
This proposal specifies **PoBLS (Proof of BLS)**, the hybrid ECDSA/BLS12-381 cryptographic authorization and signature mechanism implemented in the KRISTA network. PoBLS allows validator nodes to perform deterministic signing operations (such as block coordinator signatures and VRF seed proofs) using the BLS12-381 curve while maintaining identity binding and compatibility with the network's standard secp256k1 (ECDSA) address infrastructure.

## Motivation
In standard cryptographic consensus:
1. **ECDSA Signatures** (on the secp256k1 curve) are non-deterministic (without RFC 6979) and do not support signature aggregation, making them unsuitable for scalable quorums or unpredictable Verifiable Random Functions (VRFs) where grinding must be prevented.
2. **BLS12-381 Signatures** are deterministic and pairing-friendly, making them ideal for VRFs and aggregate signatures.
3. However, the KRISTA network's identity layers, wallets, and masternode registrations are built on secp256k1.

PoBLS bridges these two curves by implementing a dual-signature authorization scheme that proves authorization of a BLS key via an ECDSA signature, and validates messages via a BLS signature.

## Specification

### 1. Key Derivation and Pairing
Every active validator (Masternode or registered miner) possesses a standard secp256k1 private key $s_{\text{ECDSA}}$ and public key $P_{\text{ECDSA}}$.

To participate in PoBLS consensus:
1. The node derives a BLS12-381 secret key $s_{\text{BLS}}$ deterministically from its 32-byte `secp256k1` private key via RFC-compliant `blst::SecretKey::keygen` (`DeriveBLSFromCKey` in `src/crypto/bls.cpp`), or context-bound via `DeriveEphemeralBLSFromCKey(key, contextHash)`:

   $$
   s_{\text{BLS}} = \text{BLST}\underline{\hspace{0.4em}}\text{KeyGen}(s_{\text{ECDSA}})
   $$

2. The corresponding compressed 48-byte BLS12-381 public key $P_{\text{BLS}}$ is calculated as a point on the $G_1$ group:

   $$P_{\text{BLS}} = s_{\text{BLS}} \times G_1$$

   Where $G_1$ is the generator of the $G_1$ subgroup on the BLS12-381 curve.

3. To bind the derived BLS public key to the node's `secp256k1` identity and prevent public key spoofing attacks, the node signs the double-SHA256 hash of $P_{\text{BLS}}$ using its `secp256k1` private key:

   $$\text{sig}_{\text{auth}} = \text{Sign}_{\text{ECDSA}}(\text{Hash}(P_{\text{BLS}}), s_{\text{ECDSA}})$$

   Furthermore, upon first valid on-chain participation, the mapping $(P_{\text{ECDSA}} \mapsto P_{\text{BLS}})$ is pinned in LevelDB (`PinBLSPubKey` / `GetPinnedBLSPubKey`), preventing post-hoc BLS key rotation or VRF/ticket grinding. Under `UPGRADE_HARDENING_V4` (Height `1`), `PinnedBLSEntry` records `blockHash` alongside `nHeight` and evaluates `MakeActiveChainPinPredicate` (`PinActivePredicate`) so pins from disconnected/stale fork branches never block or conflict with the active chain, while Coin-Lock, Funded PoW-Lock, and Zero-Coin registrations also pin `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on-chain (`VerifyAdamOrDip3Signature` enforces exact binding).

---

### 2. Message Signing
When signing a message $M$ (such as a block header hash or the previous VRF rolling seed):
1. The node generates a BLS12-381 signature $\text{sig}_{\text{BLS}}$ on the G2 group:

   $$\text{sig}_{\text{BLS}} = \text{Sign}_{\text{BLS}}(M, s_{\text{BLS}})$$

2. The resulting hybrid signature payload consists of the tuple:

   $$\text{HybridSignature} = \left(\text{sig}_{\text{BLS}}, P_{\text{BLS}}, \text{sig}_{\text{auth}}\right)$$

---

### 3. Verification Protocol (`VerifyBLSWithECDSAFallback`)
When validating a hybrid signature against the expected validator's secp256k1 public key $P_{\text{ECDSA}}$:

```mermaid
graph TD
    Start["Verify Hybrid Signature"] --> CheckECDSA["Verify sig_auth is valid ECDSA signature of SHA256D(P_BLS) by P_ECDSA"]
    CheckECDSA -- "Fail" --> Reject["Reject Signature"]
    CheckECDSA -- "Pass" --> CheckBLS["Verify sig_BLS is valid BLS signature of message M under P_BLS"]
    CheckBLS -- "Fail" --> Reject
    CheckBLS -- "Pass" --> Accept["Accept Signature"]
```

1. **Step 1: Authorization Check**:
   Verify that $\text{sig}_{\text{auth}}$ is a valid secp256k1 ECDSA signature signing $\text{Hash}(P_{\text{BLS}})$ (the double-SHA256 digest of $P_{\text{BLS}}$) using the public key $P_{\text{ECDSA}}$.
   If this check fails, the verification aborts and returns `false`. This prevents an attacker from generating a valid BLS signature using a public key they created but did not authorize with the node's identity key.

2. **Step 2: BLS Verification**:
   Verify that $\text{sig}_{\text{BLS}}$ is a valid BLS12-381 signature of the message $M$ using the public key $P_{\text{BLS}}$.
   The signature is verified via pairing:

   $$e(\text{sig}_{\text{BLS}}, G_1) == e(H_2(M), P_{\text{BLS}})$$

   Where $H_2(M)$ is the hash-to-curve function mapping the message to a point on the G2 group, and $e$ is the bilinear pairing operator.

If both checks pass (and $P_{\text{BLS}}$ matches the active-branch pinned key in `GetPinnedBLSPubKey(..., MakeActiveChainPinPredicate(...))` / V4 registration pool binding if already pinned), the hybrid signature is valid.

---

### 4. PoBLS Ticket Derivation & XOR Distance Ranking
Each valid ADAM partial solution embeds a `CBLSSignedData` payload $(P_{\text{BLS}, i}, \text{sig}_{\text{BLS}, i}, \text{sig}_{\text{auth}, i})$. From this payload, `ExtractPoBLSTicketFromSolution` (`src/adam/adam_election.cpp`) derives a deterministic 256-bit lottery ticket $T_i$:

$$T_i = \text{SHA256D}\left(P_{\text{BLS}, i} \mathbin{\Vert} \text{sig}_{\text{BLS}, i} \mathbin{\Vert} H\right)$$

Against the block target $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H)$ (`ComputePoBLSTarget`), `ComputePoBLSXORDistance` computes the metric distance $D_i = |T_i \oplus T_{\text{target}}|$, and `RankValidatorsByPoBLSDistance` orders elected validators (prioritizing keys matured for `ADAM_VRF_KEY_MATURITY = 100` blocks ahead of newer keys under `UPGRADE_HARDENING_V4`) in ascending order of $D_i$ for deterministic fallback coordinator rotation (`GetAdamFallbackCoordinatorForSlot`).

## Backward Compatibility
* PoBLS signatures are mandatory for VRF proofs (`vAdamVRFProof`), Coordinator signatures (`vAdamCoordinatorSig`), and miner partial solutions (`vAdamSolutions`) in all Version 11 and Version 12 blocks (starting at block height `200`).
* **KTDIP3 Pure Operator BLS (`KTIP-0014`)**: Once `UPGRADE_DIP3` is active (`1` on Mainnet & Testnet), deterministic Masternodes sign blocks and VRF proofs exclusively with their operator BLS key (`SignBLSOperatorOnly`, leaving `ecdsaSig` empty without `PinBLSPubKey`), verified uniformly alongside legacy / `Coin-Lock` / `PoW-Lock` validators via `VerifyAdamOrDip3Signature`.
* Legacy block hashes prior to height 200 do not utilize PoBLS.

## Reference Implementation
* Derivation, key pinning, and hybrid signature routines: `src/crypto/bls.h` and `src/crypto/bls.cpp`.
* VRF proof serialization, PoBLS ticket XOR ranking, and verification (`VerifyAdamOrDip3Signature`): `src/adam.h`, `src/adam/adam_election.cpp`, and `src/adam/adam_puzzle.cpp`.
* Dynamic BFT LLMQ (`5 -> 9 -> 11 -> 15` scaling, `4-of-5` up to `11-of-15` via `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` under `UPGRADE_HARDENING_V4` [Height `1`]; pre-V4 `3-of-5` up to `8-of-15`) BLS12-381 signature aggregation: `src/llmq.h` and `src/llmq.cpp`.
