# Trustless Shared Masternode (Shared MN) Desktop Wallet Tutorial

This guide explains step-by-step how **2 to 5 independent wallet holders can pool a single `4,200 KRISTA` Masternode collateral** in the KristaTech desktop wallet without giving custody or private keys to anyone.

---

## 1. The Concept in 1 Minute

Normally, running one KristaTech Masternode requires `4,200 KRISTA` from a single owner. With **Trustless Shared Masternodes (`KTIP-0013`)**, a group such as:
- **2 partners** contributing **`2,100 KRISTA` each** (50% / 50%), or
- **5 partners** contributing **`840 KRISTA` each** (20% each)

can run one Masternode together.

### Why is it called "Trustless"?
- **Nobody sends coins to a coordinator:** Every partner locks their share in one atomic transaction directly into a consensus-enforced **Taproot vault (`kt1p...`)**. No coordinator or majority can steal another partner's funds.
- **Automatic reward splits:** Block rewards are accrued in `rewarddb` at protocol level directly to each partner's own payout address (`vPayees`).
- **What is a `KTSM1:...` package / `.ktsm` file?** Think of it as an **envelope of public coordination data** passed back and forth over Telegram, Matrix, Discord, or file transfer. It **never contains private keys or wallet secrets**.
- **Coordinator vs. Co-Owner:**
  - **Coordinator:** Creates the session, defines parameters, pastes incoming `KTSM1` packages together, and broadcasts the completed transaction. *Has zero ability to take other partners' coins.*
  - **Co-Owner:** Pastes the `KTSM1` package locally, independently verifies the vault and transaction outputs, and signs only their own input.

---

## 2. Before You Start (Checklist)

| Requirement | Who Needs It? | Details |
|---|---|---|
| **Up-to-date `KristaTech-Qt` wallet** | Every partner | Fully synced (`Synced` badge at top right). |
| **Spendable UTXO for your share** | Every partner | At least your share + small fee (e.g., **`2,100.01 KRISTA`** for 50% of `4,200 KRISTA`) in one UTXO with ≥ 1 confirmation. *(Tip: If your balance is fragmented, send one self-transfer of `2,101 KRISTA` first.)* |
| **1 Masternode VPS** | Coordinator / Operator | Needs only VPS **`IP:Port`**, **`96`-hex BLS PubKey**, and **`192`-hex BLS PoP**. *(Never enter the VPS BLS secret key into the wizard.)* |
| **Any chat / file channel** | Group | Telegram, Matrix, Discord, email, etc. to pass `KTSM1:...` strings or `.ktsm` files. |

---

## 3. Big Picture: Who Sends What, When?

Using **Alice (Coordinator, 50% = `2,100 KRISTA`)** and **Bob (Co-Owner, 50% = `2,100 KRISTA`)**:

```mermaid
flowchart LR
    S1["Step 1: Setup\nAlice creates room -> sends KTSM1 to Bob\nBob generates identity -> sends KTSM1 back"] --> S2["Step 2: Taproot Vault\nAlice creates vault -> sends KTSM1 to Bob\nBob clicks 'Verify Vault Independently'"]
    S2 --> S3A["Step 3A: Select Funding UTXO\nAlice & Bob each add their payment\nBob sends KTSM1 back to Alice"]
    S3A --> S3B["Step 3B: Audit & Sign PSBT\nAlice prepares & signs -> sends to Bob\nBob audits & signs -> Alice broadcasts (wait 15 confs)"]
    S3B --> S4["Step 4: Register (Round 1 -> Round 2)\nAlice prepares registration -> Round 1 Code (Alice<->Bob)\nRound 2 Approve (Bob->Alice) -> Alice registers!"]
```

> **Guided Coach Bar:** The **"What To Do Right Now"** banner at the top of the wizard tells you the exact next step for your current role and lets you import/share with one click via **`Paste Code`** / **`Copy Code`**. Need a refresher anytime? Click **`? Quick Guide`** in the top bar.  
> **Pro Tip:** You do **not** need to type anything into the manual PubKey boxes! Each partner clicks **`Create My Identity`**, then passes the session back and forth using **`Copy Code`** (or **`Copy Status Code`**) and **`Paste Code`** (or **`Paste Invite / Update`**).

---

## 4. Scenario A: Setup with Known Partners (Alice & Bob)

On both wallets, open the wizard via:  
**`Masternodes`** → **`Shared`** tab → **`Open Wizard`** *(or click **`+ Create / Join Shared MN`** in the `Masternodes` footer)*

---

### Step 1 — Setup & Partners (`1. Setup & Partners`)

**1) Alice (Coordinator):**
1. Under **What Do You Want To Do?**, ensure **`Start New Shared MN (Coordinator)`** is selected.
2. Under **2. Partnership Plan & Safety Rules**, click the **`2 Partners × 50%`** quick preset. *(Or choose 3, 4, or 5 partners as needed. A plain-language summary shows partner count, collateral, and ~15-day lock time; **`▸ Advanced Settings (Lock Time / Admin Threshold / Fee)`** and **`▸ Add Partner Manually (Optional)`** stay collapsed unless you need custom values.)*
3. Under **1. My Identity (One-Click Generate)**, click **`Create My Identity`**.
   - A **`kt1q...`** Mainnet SegWit payout address and **`02...`/`03...`** compressed pubkey appear.
   - *(Note: `kt1q...` is a **Mainnet** Bech32 address; KristaTech Testnet addresses start with `tk1q...`.)*
4. Alice now appears as participant `1/2` (`50%`) in the table.
5. Click **`Copy Code`** *(or **`Copy Status Code`** / **`Save to File`** in the top bar)* and send it to Bob.

**2) Bob (Co-Owner):**
1. Click **`Paste Code`** *(or **`Paste Invite / Update`** at the top)*, paste Alice's `KTSM1:...` text, and click **`Load & Verify`**.
   - Bob's role automatically switches to **`Join Invite (Co-Owner)`**; Coordinator setup controls are hidden and replaced by the read-only **2. Coordinator Partnership Terms (Read-Only)** card (`2 Partners × 50%`).
2. Click **`Create My Identity`**.
   - Bob is automatically appended as participant `2/2` (**`50%`**).
3. Click **`Copy Code`** and send the updated package back to Alice.

**3) Alice (Coordinator):**
1. Click **`Paste Code`** to load Bob's reply.
2. Verify the summary line reads **`✓ Total shares: 100% — 2/2 participants ready.`** *(All splits use intuitive `%` values with at least `20%` per partner totaling `100%`.)*
3. Click **`Next →`** to move to Step 2. *(Wait before sending anything else to Bob — generate the vault in Step 2 first so one package carries everything.)*

---

### Step 2 — Taproot Vault (`2. Taproot Vault`)

Low-level cryptographic hashes (Tweaked Owner PubKey, Tapscript Merkle Root, CTV Template Hash) are tucked cleanly under **`▸ Technical Cryptographic Details (Taproot / CTV)`** if you ever want to inspect them.

**1) Alice (Coordinator):**
1. Click **`Create & Verify Vault`**.
   - The wizard derives the shared address and automatically verifies it locally, showing **`✓ Verified locally`**.
2. Click **`Copy Code`** and send it to Bob.
3. Click **`Next →`** to advance to Step 3.

**2) Bob (Co-Owner):**
1. Click **`Paste Code`** to load Alice's package.
2. Click **`Verify Vault Independently`**.
   - *Why required?* Bob's own node recomputes the deterministic Taproot vault, `OP_CTV` refund hash, and admin leaf to prove Alice did not tamper with the destination address. **`Next →`** stays locked until local verification succeeds.
3. Click **`Next →`** to advance to Step 3.

---

### Step 3 — PSBT Funding (`3. PSBT Funding`)

#### Round 3A: Each Partner Declares Their Funding Input
1. **Both Alice and Bob** do the following in their own wallet:
   - Click **`Refresh Balance`** and select a spendable UTXO covering your share (`>= 2,100.01 KRISTA`).
   - Click **`New Change Address`** next to **Change Address** (so leftover coins return safely to your wallet).
   - Click **`Add My Payment to Session`**.
2. **Bob** clicks **`Copy Code`** and sends it to Alice. *(With 3–5 partners, each co-owner adds their payment and sends their `KTSM1` to the Coordinator.)*

#### Round 3B: Build, Independently Audit, and Sign
1. **Alice** clicks **`Paste Code`** to merge Bob's input, then clicks **`Prepare Joint Payment`**.
2. Alice checks and signs her share:
   - Click **`Audit Payment`** — confirms exact `4,200 KRISTA` to the verified Taproot vault, your exact change, and zero unknown outputs.
   - Click **`Sign My Share`** (unlock wallet if prompted).
   - Click **`Copy Code`** and send it to Bob.
3. **Bob** clicks **`Paste Code`**, then clicks:
   - **`Audit Payment`** (never skip — protects against swapped outputs!).
   - **`Sign My Share`**.
   - Click **`Copy Code`** and send it back to Alice.

#### Round 3C: Broadcast & Wait 15 Confirmations
1. **Alice** clicks **`Paste Code`** (table shows `✓ Signed` for all participants).
2. Click **`Combine All Signatures & Broadcast`** and confirm the dialog.
3. Click **`Copy Code`** and send to Bob so both wallets track the confirmation bar.
4. Once **`15 / 15` confirmations** (~7.5 minutes) are reached, **`Next →`** unlocks.

---

### Step 4 — Register & Operator (`4. Register & Operator`)

> **⚠️ CRITICAL RULE (Between Round 1 and Round 2):**  
> Do **NOT close the wizard dialog or lock your wallet** between clicking **`Round 1: Generate Security Code`** and completing **`Round 2: Approve Registration (Sign)`**. Single-use MuSig2 secret nonces live strictly in RAM (never written to disk) for security.

#### On the VPS Operator Server
Run on the VPS:
```bash
kristatech-cli protx bls_generate
```
- Put `secret` into `~/.kristatech/activemasternode.conf` (`chmod 600`) as `<alias> <activemasternodeprivkey> <bls_secret>` (keeping only `masternode=1` in `kristatech.conf`) — **never share `secret` or enter it into the wizard**.
- Give the Coordinator only: **`IP:Port`**, **`public`** (96 hex chars), and **`pop`** (192 hex chars).

#### Registration Flow
1. **Alice (Coordinator prepares draft):**
   - Fill `VPS IP:Port`, `Operator BLS PubKey`, `Operator BLS PoP`.
   - Click **`New Voting Address`** for Voting Address (and set optional **`Operator Reward Share (%)`**, e.g. `5.00 %`).
   - Click **`Prepare Masternode Registration`**.

2. **Round 1 (Security Code Exchange — Alice ↔ Bob):**
   - Alice clicks **`Round 1: Generate Security Code`** → **`Copy Code`** → send to Bob.
   - Bob clicks **`Paste Code`** → **`Round 1: Generate Security Code`** → **`Copy Code`** → send to Alice.
   - Alice clicks **`Paste Code`** → **`Copy Code`** → send the complete Round-1 package back to Bob (both wallets now show `2/2` nonces received).

3. **Round 2 (Approve Registration — Bob → Alice) & Broadcast:**
   - Bob clicks **`Paste Code`** → **`Round 2: Approve Registration (Sign)`** → **`Copy Code`** → send to Alice.
   - Alice clicks **`Round 2: Approve Registration (Sign)`**, pastes Bob's Round-2 `KTSM1`, and clicks **`Aggregate Signatures & Register MN`**!

Click **`Query Chain Status`** to confirm your Shared Masternode is live on-chain.

---

### Step 5 — Exits & Operator Rotation (`5. Coop / CTV Exit`)

Leave Step 5 untouched while your Masternode is active. Whenever you want to exit or swap operators:
- **A) Instant Cooperative Exit (all partners online):** No need to wait for the CSV timelock — Coordinator clicks **`Prepare Instant Exit`**, run **`Round 1: Generate Security Code`** → **`Round 2: Approve Exit (Sign)`** → **`Aggregate & Broadcast Coop Exit`**.
- **B) Emergency Unilateral CTV Exit (if a partner disappears):** Once the `csvLock` countdown matures (`43,200` blocks ≈ 15 days on Mainnet), **any single partner** can click **`Build & Broadcast Emergency CTV Exit`** unilaterally — consensus guarantees all `4,200 KRISTA` (minus exit fee) returns proportionally to **every co-owner's payout address**.
- **C) Rotate Operator (`Rotate Operator (3-of-5 Tapscript)` tab in Step 4):** Coordinator enters new VPS BLS PubKey/PoP and clicks **`Prepare Operator Change`**; at least `adminM` co-owners click **`Add Admin Approval`** and share `KTSM1`; Coordinator broadcasts **`Threshold Met — Broadcast`**. *Rotation cannot alter payouts or collateral split.*

---

## 5. Scenario B: Finding Co-Owners via the P2P Marketplace (`KTSMOFFER1` / `KTSMJOIN1`)

The **`Masternodes → Shared`** view provides a **3-sub-tab P2P marketplace** (`PROTOCOL_VERSION = 71013`, persisted locally in `<datadir>/sharedmn_offers.dat`). Its header toolbar offers **`Paste Code`** (accepts `KTSMOFFER1:` or `KTSMJOIN1:`), **`Open .ktsm`**, **`Refresh`**, **`Open Wizard`**, and **`+ Publish Offer`**.

- **Sub-tab 1 — `Open Offers` (Card Marketplace):**
  - **Coordinator (Publish):** Click **`+ Publish Offer`** in the header toolbar to open the quick-publish modal *(defaults to **`8,640` blocks / ~3 days** CSV lock; or expand **`4. Optional: Publish Open Offer to Network (Find Partners)`** inside Step 1 of the wizard)*, choose a spendable Proof-of-Funds UTXO (`≥ 15` confs), enter an optional contact note (`≤ 64` ASCII chars), and click **`Sign & Broadcast`**. Your own offer cards expose **`View Requests`** and **`Cancel Offer`** (which broadcasts a signed `shmnocancel` tombstone removing the offer and its pending join requests across the network).
  - **Co-Owner (Discover & Join):** Filter cards by search text, **`Min Slots`**, **`Max Lock`**, **`Max Share`**, or toggle **`Eligible Only`** to show only slots covered by your wallet's single UTXOs (`≥ 15` confs). Click **`Quick Join`** to sign and broadcast a **`shmnjoin` (`KTSMJOIN1:`)** request and automatically create a local session draft — or click **`Open in Wizard`** / **`Copy`** (or import a raw `KTSMOFFER1:` string via **`Paste Code`**). *(Offers with a CSV lock longer than `7` days display a lock-duration warning.)*
- **Sub-tab 2 — `Active Shared MN`:**
  - Lists registered on-chain **KTDIP3 v3** Shared Masternodes with quick access to `3-of-5` operator rotation, instant cooperative exit, and emergency CTV exit.
- **Sub-tab 3 — `Sessions & Requests`:**
  - **Incoming Join Requests (Applicants to Your Offers):** Review incoming `shmnjoin` (`KTSMJOIN1:`) applications and click **`Accept & Add`** to add an applicant directly into your wizard session.
  - **My Outgoing Join Requests:** Track join requests you have broadcast to other coordinators.
  - **My Local Shared MN Sessions:** Resume, open, or delete saved session drafts stored in `<datadir>/sharedmn_sessions/`.

---

## 6. FAQ

- **Why does "Create My Identity" produce a `kt1q...` address?** `kt` is KristaTech's **Mainnet** Bech32 prefix (`kt1q...` = SegWit v0, `kt1p...` = Taproot v1). Testnet uses `tk1q...` / `tk1p...`.
- **Is it safe to paste `KTSM1:`, `KTSMOFFER1:`, or `KTSMJOIN1:` in public chat?** Yes — they contain only public keys, payout addresses, UTXO references, and signed coordination/draft metadata, with **zero private keys**.
- **What if I accidentally close the wizard?** Sessions in Steps 1–3 are saved on disk under **Saved Sessions** (and under **`Masternodes → Shared → Sessions & Requests`**). Only an in-progress MuSig2 `Round 1 → Round 2` session wipes its RAM security code on close; simply click **`Reset Signing Rounds`** (**`Reset Exit Rounds`** in Step 5) with your partners to restart Round 1 cleanly.
