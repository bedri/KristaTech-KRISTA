# KristaTech (KRISTA) Treasury Governance Charter & Transparency Standard (`v2.4.0.0`)

## 1. Purpose & Core Principle
Sustainable Layer-1 infrastructure requires funding for independent security audits, bug bounties, public block explorers, seed nodes, and exchange integrations. At the same time, the community rightly rejects opaque "black-box" developer taxes.

KRISTA addresses this at **consensus level** rather than relying solely on promises: from Block `200`, the Developer Treasury operates under **KTIP-0011 (`SEC-09`) Dual Cryptographic Custody**, enforced by every full node on the network (`src/validation_treasury.cpp`), combined with **CLI/RPC Masternode quorum tooling (`treasury`)** and **MESCAL Timelocked/Multisig Vaults** for approved disbursements.

---

## 2. On-Chain Treasury Mechanics (Code-Accurate)

### 2.1 Addresses, Key & Activation Parameters
| Parameter | Mainnet | Testnet | Regtest |
|---|---|---|---|
| **Developer Fund Address** | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | `ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy` | `kt5KNitasi4bEHbQQCrpy6445nJD7uSVNux` |
| **Treasury Key (`strTreasuryPubKey`)** | `022fde6139ab4727f5a3d60a716ad63c57a417e169ceec2c98cba5498df5e8340f` | `03b4394f...` | `043969b1...` (public test key) |
| **Governance Activation (`nTreasuryGovernanceStartHeight`)** | `200` | `200` | `100` |
| **Base Epoch Settlement (`nTreasuryPayoutInterval`)** | `240` blocks (`~2h`) | `20` blocks | `10` blocks |
| **LLMQ Quorum Epoch Window** | `100` blocks (`~50m`) | `10` blocks | `10` blocks |

### 2.2 Exact Revenue Sources (Full Transparency — Zero Hidden Flows)
1. **Base Developer Treasury (`7.0%` of gross block reward):**
   - Withheld from Block `2` onward (`1.19000000 KRISTA`/block in Period 0, decaying by `-2.15%` quarterly alongside gross block emission).
   - Settled via stateless `240`-block epoch payouts (`285.60 KRISTA` per full Period 0 epoch on Mainnet; `[2..240]` = `284.41 KRISTA`) directly to `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`.
2. **Unclaimed Slot Accruals (`50%` via `rewarddb`, paired with `50%` Permanent Burn):**
   - Under [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger.md) and [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification.md) (`src/masternode-payments.cpp`), whenever an elected ADAM miner seat or an LLMQ signer slot is unclaimed in a block:
     - **`50%`** is permanently destroyed on-chain via zero-UTXO `OP_RETURN <"KTBRN">` (reducing `nMoneySupply` irreversibly), and
     - **`50%`** accrues to `DeveloperFundAddress()` inside `rewarddb`, flushing automatically at zero claim fee when reaching the Period 0 threshold (`4.20000000 KRISTA`) or `2,880`-block inactivity window.
   - Anyone can verify both live treasury balances and `OP_RETURN <"KTBRN">` burns in real time with `gettxoutsetinfo`, `getrewardledgerinfo`, `getaccruedreward KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`, and `treasury info`.

### 2.3 `KTIP-0011` (`SEC-09`) Dual Cryptographic Custody
Spending any UTXO locked to `DeveloperFundAddress()` at height $H \ge nTreasuryGovernanceStartHeight$ requires **three minimal `scriptSig` pushes** (`<ecdsaSig> <pubKey> <qsig>`):
1. **Normalized Canonical Hash (`txTmp.GetHash()`):** Every treasury input has `<qsig>` stripped down to `<ecdsaSig> <pubKey>`, creating canonical `txTmp`.
2. **Dynamic `2/3` BFT LLMQ Quorum Authorization (`BLSDomain::LLMQ_TREASURY`):** `<qsig>` must pass `CQuorumSignature::Verify(txTmp.GetHash(), quorum, ..., BLSDomain::LLMQ_TREASURY)` under BLS domain tag `"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_TREASURY_V1_"` with $\lfloor 2N/3 \rfloor + 1$ active Masternode operator signatures (`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`).
3. **Treasury Key ECDSA Authorization (`strTreasuryPubKey`):** `<ecdsaSig> <pubKey>` is strictly validated (`DERSIG | LOW_S | STRICTENC`) against `strTreasuryPubKey`.

Neither the core team (`strTreasuryPubKey`) nor Masternodes alone can move a single satoshi from `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`.

### 2.4 Cold-Custody Policy & Long-Term Roadmap for `strTreasuryPubKey`
- Because `strTreasuryPubKey` is a single secp256k1 key on Mainnet, it is maintained strictly in offline cold storage with geographically separated split backups (so key loss cannot permanently lock the treasury).
- To preserve `v2.4.0.0` protocol stability without unnecessary hard forks, consensus rules remain unchanged; long-term, a scheduled governance upgrade may replace single-key ECDSA custody with a threshold/Taproot script policy. Immediately today, approved treasury disbursements can already be routed into public, timelocked **MESCAL Taproot Vaults** (Section 5).

---

## 3. Public Allocation Framework & Early-Stage Discipline (`M < 25`)

### 3.1 Target Allocation Caps
Approved disbursements follow these public ceiling ratios:
- **40% — Independent Security Audits & Bug Bounty:** External C++/cryptography code reviews, responsible-disclosure payouts, and public bounty escrows (MESCAL Vault B).
- **30% — Core Protocol & Public Infrastructure:** Public Web Block Explorer, Seed infrastructure, reproducible Windows/Linux/macOS release signing, and developer grants.
- **20% — Ecosystem, Libraries & Exchange Integrations:** SDKs, mining/monitoring tools, explorer APIs, and liquidity/exchange listing infrastructure.
- **10% — Community & Educational Initiatives:** Technical tutorials, translations, testing bounties, and community tooling.

### 3.2 Early-Stage Commitment While `M < 25`
While the network is bootstrapping (`active valid KTDIP3 Masternodes M < 25`), core-operated nodes naturally form a larger share of the LLMQ quorum. During this bootstrap phase:
- **Zero discretionary or team-operational spending** will be executed from the Mainnet Treasury.
- Any expenditure while `M < 25` is strictly restricted to:
  1. Verifiable third-party **Security Audits / Bug Bounty** payouts/escrows, or
  2. Moving accumulated funds transparently into a publicly announced **timelocked multisig MESCAL Treasury Reserve Vault** (Vault A) with all UTXOs and release conditions visible on-chain.

### 3.3 Monthly On-Chain Transparency Report Standard
On the 1st of each month, the maintainers publish a single-page report containing:
1. Full `gettxoutsetinfo`, `getrewardledgerinfo`, and `treasury info` JSON snapshots (chain UTXO supply + Base Treasury balance + `rewarddb` accrual).
2. Every treasury spend `txid`, canonical `OP_RETURN` memo tag (e.g. `KT-TREASURY:AUDIT-2026-01`), recipient category, and participating LLMQ `quorumHash` / signer indices.
3. Any active MESCAL vault Taproot addresses (`kt1p...` Mainnet / `tk1p...` Testnet), compiled JSON definitions, and `nLockTime` maturity heights.

---

## 4. Operator Governance Runbook (`treasury` RPC / CLI)

Mainnet rotates the LLMQ committee every **100 blocks (~50 minutes)**. Always check `blocksUntilNextRotation` via `treasury info` and initiate multi-operator signing right after a rotation boundary so all shares validate against the same `quorumHash`.

### Step 1: Proposer (Cold Treasury Key Holder)
Create a standard raw transaction spending `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` UTXOs (`createrawtransaction` requires valid base58/bech32 addresses, so append the `OP_RETURN` memo output using `kristatech-tx outscript`), then sign with `treasury signproposal`:
```bash
# 1) Create unsigned raw tx spending treasury UTXO(s) and append OP_RETURN memo ("KT-TREASURY:AUDIT-01")
RAWTX=$(kristatech-cli createrawtransaction \
  '[{"txid":"<TREASURY_UTXO_TXID>","vout":1}]' \
  '{"<RECIPIENT_OR_MESCAL_VAULT>":500.0,"KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP":499.99}')
RAWTX=$(kristatech-tx "$RAWTX" outscript="0:RETURN 'KT-TREASURY:AUDIT-01'")

# 2) Sign ECDSA layer with strTreasuryPubKey (creates canonical 2-push proposal)
SIGNED=$(kristatech-cli treasury signproposal "$RAWTX")
# Share SIGNED["hex"] and target spendHeight with the active LLMQ Masternode operators
```

### Step 2: Independent Masternode Operators (Works on Hot Nodes & Wallets)
Each quorum member inspects the proposal independently, verifies the destination, amount, fee, `opReturnText`, `ecdsaVerified: true`, and `blocksUntilNextRotation`, then emits a `BLSDomain::LLMQ_TREASURY` share:
```bash
# Check active quorum & whether this node holds an eligible signer key
kristatech-cli treasury info <TARGET_SPEND_HEIGHT>

# Audit decoded inputs, outputs, OP_RETURN memo, ECDSA validity, and canonicalSigningHash
kristatech-cli treasury inspect "<PROPOSAL_HEX>" <TARGET_SPEND_HEIGHT>

# Sign canonicalSigningHash with local LLMQ operator key(s) (auto-detects Single-IP Multi-MN)
kristatech-cli treasury signshare "<PROPOSAL_HEX>" <TARGET_SPEND_HEIGHT>

# Optional: restrict signing to one specific MN collateral on a Single-IP Multi-MN host
kristatech-cli treasury signshare "<PROPOSAL_HEX>" <TARGET_SPEND_HEIGHT> "<COLLATERAL_TXID>" <COLLATERAL_VOUT>
```
Operators only publish the returned `"shares"` objects (`{"txhash","outidx","sig"}`) — never private keys.

### Step 3: Aggregator / Broadcaster (Any Synced Node)
Once $\ge \text{threshold}$ valid shares are collected, anyone can combine, verify against consensus, and broadcast:
```bash
# Aggregate shares into compact CQuorumSignature and verify full script + quorum rules (extract FINAL["hex"])
FINAL=$(kristatech-cli treasury combine "<PROPOSAL_HEX>" '[{"txhash":"...","outidx":0,"sig":"..."}, ...]' <TARGET_SPEND_HEIGHT>)

# Independently verify finalized tx hex (FINAL["hex"]) before relay
kristatech-cli treasury verify "<FINAL_HEX>" <TARGET_SPEND_HEIGHT>

# Broadcast to network
kristatech-cli sendrawtransaction "<FINAL_HEX>"
```

---

## 5. Compiler-Verified MESCAL Treasury Vault Templates

All three templates below have been compiled and round-trip verified against KristaTech's `CMescal` compiler (`LEGACY` P2SH, `TAPSCRIPT` P2TR via `compilemescaltotaproot`, and `CMescal::Decompile`).

> [!IMPORTANT]
> **Replace Example Public Keys Before Locking Real Funds:** The 33-byte compressed keys below and the example Taproot `internal_pubkey` (BIP-341 NUMS key `50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0`, ensuring pure script-path enforcement with no unilateral key-path spend) are valid test keys for immediate `compilemescaltotaproot` verification. Replace every committee/auditor pubkey and lock height before locking Mainnet coins.

### Vault A: `3-of-5` Timelocked Treasury Reserve Vault
Forces a minimum block-height maturity (`lock-time`) **and** `3-of-5` committee signatures before reserves unlock:
```json
{
  "basic": {
    "ReserveUnlockHeight": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 131400 }
      ]
    },
    "ReserveCommittee3of5": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 3 },
        { "name": "n", "type": "number", "value": 5 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337",
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
            "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
          ]
        }
      ]
    }
  },
  "contract": {
    "TreasuryReserveVault": {
      "actions": [
        { "type": "basic", "name": "ReserveUnlockHeight" },
        { "type": "basic", "name": "ReserveCommittee3of5" }
      ]
    }
  },
  "active_contract": "TreasuryReserveVault"
}
```
Compile to P2TR (Tapscript):
```bash
kristatech-cli compilemescaltotaproot '<VAULT_A_JSON>' "50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0"
```

### Vault B: Bug Bounty & Security Audit Dual-Path Escrow
- **`true` branch (Witness `1`):** Immediate payout when `2-of-3` (Researcher + Lead Maintainer + Independent Reviewer) approve a valid security report.
- **`false` branch (Witness `0`):** After the escrow expiry block (`262800`), unspent bounty funds can be clawed back safely by `2-of-2` Treasury Stewards.
```json
{
  "basic": {
    "SelectEscrowBranch": {
      "role": "stack-input"
    },
    "BountyAward2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337"
          ]
        }
      ]
    },
    "ClawbackLockHeight": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 262800 }
      ]
    },
    "TreasuryClawback2of2": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 2 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
            "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
          ]
        }
      ]
    }
  },
  "condition": {
    "BountyReleaseOrClawback": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "SelectEscrowBranch" }
      ],
      "true": [
        { "type": "basic", "name": "BountyAward2of3" }
      ],
      "false": [
        { "type": "basic", "name": "ClawbackLockHeight" },
        { "type": "basic", "name": "TreasuryClawback2of2" }
      ]
    }
  },
  "contract": {
    "BugBountyAuditEscrow": {
      "actions": [
        { "type": "condition", "name": "BountyReleaseOrClawback" }
      ]
    }
  },
  "active_contract": "BugBountyAuditEscrow"
}
```

### Vault C: Quarterly Milestone Tranche Vault
Locks approved grant/infrastructure tranches so funds unlock only at fixed quarterly block heights (`CLTV`) with `2-of-3` sign-off (Grantee + Core Maintainer + Community Auditor):
```json
{
  "basic": {
    "TrancheMaturity": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 259200 }
      ]
    },
    "MilestoneSignoff2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b"
          ]
        }
      ]
    }
  },
  "contract": {
    "QuarterlyTrancheVault": {
      "actions": [
        { "type": "basic", "name": "TrancheMaturity" },
        { "type": "basic", "name": "MilestoneSignoff2of3" }
      ]
    }
  },
  "active_contract": "QuarterlyTrancheVault"
}
```
