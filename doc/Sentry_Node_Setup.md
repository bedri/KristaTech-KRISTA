# Sentry Node (Proxy Relay) Setup Guide

Sentry Node architecture is an advanced infrastructure pattern designed to protect your real `4,200 KRISTA` KTDIP3 Masternode (and its operator BLS quorum/coordinator signing keys) from targeted DoS/DDoS attacks on KristaTech (**v2.3.1.0**, `PROTOCOL_VERSION = 71009`, `MIN_PEER_PROTO_VERSION = 71009`).

In this layout, your active Masternode is completely shielded from the public internet (runs behind a private subnetwork or rejects all direct inbound connections) and communicates with the P2P network exclusively via DDoS-protected relay servers (Sentry Nodes) using BIP-324 v2 encrypted transport (`v2transport=1` enabled by default; both Sentry and Masternode must run protocol `>= 71009`).

---

## How It Works

```mermaid
graph TD
    Attacker["Attacker / Botnet"] -- "DDoS Attack" --x Sentry["Sentry Node - DDoS Protected IP"]
    Sentry -- "Secure P2P Relay" --- Masternode["Masternode - Hidden Private IP"]
    Masternode -- "outbound connection" --> Sentry
```

* **Sentry Node (Edge Server):** A public VPS hosted on a DDoS-protected provider (OVH, Path.net, Cloudflare Magic Transit, etc.). The public network only interacts with this node's IP.
* **Masternode (Core Server):** The server running your masternode key. It does not accept any inbound public connections (`listen=0`) and only makes outbound connections to your own Sentry node.

---

## Setup Steps

### 1. Configure the Sentry Node (Edge Server)
Set up a standard `kristatechd` daemon on your public DDoS-protected Sentry server. This node does not need collateral, wallet funds, or masternode private keys.

Edit your `kristatech.conf` file using explicit relay-only isolation flags (high inbound capacity with wallet, staking, and masternode signing disabled):
```ini
# Sentry Node Config (Stateless Public Relay, Protocol 71009 / BIP-324)
server=1
daemon=1
listen=1
port=27999
maxconnections=256
v2transport=1
masternode=0
staking=0
disablewallet=1
```

Save your Sentry server's public IP address (e.g., `198.51.100.50`).

---

### 2. Configure the Real Masternode (Hidden)
On your hidden masternode server, edit your `kristatech.conf` file so it initiates outbound P2P links **exclusively** to your own Sentry node(s) and **never advertises its real IP address**:

```ini
# Masternode Configuration (Hidden Validator)
server=1
daemon=1
txindex=1
listen=0 # Deny all incoming public P2P connections
v2transport=1 # BIP-324 v2 encrypted transport (default: 1)

# Connect ONLY to your own Sentry node(s)
connect=198.51.100.50:27999

# IMPORTANT: Do NOT set externalip= to your hidden server's real IP!
# If your Cold Controller ProRegTx registration announces a public endpoint, point the service address
# to your DDoS-protected Sentry IP (198.51.100.50:27999).

# Masternode Mode
masternode=1
```

> [!NOTE]
> Masternode keys are managed via `activemasternode.conf` to support single-IP multi-masternode setups (`masternodeprivkey` is never placed in `kristatech.conf`). Because KRISTA consensus tracks active Masternodes 100% deterministically on-chain via **KTDIP3** (`BASE_NETWORK` permanent Block-1 rules on Mainnet, Testnet & Regtest: `evodb`, `ProRegTx` v2 with `4,200 KRISTA` unspent collateral, and pure operator `blsPubKeyOperator` consensus signing) alongside `UPGRADE_MODELD` (Block `200`; lag-1 `"KTLQ"` receipts at `201`), KTIP-0016 strictly excludes Masternodes from the `10`-seat ADAM miner committee (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`). Over its outbound Sentry link(s), your hidden Masternode participates seamlessly in **dynamic 2/3 BFT LLMQ quorum signing** (`4-of-5`..`11-of-15` scaling across `5->9->11->15` members, `35%` net pool signer-only), **Passive MN queue payouts (`10%`)**, and **PoBLS Coordinator duties** (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates`, `3%` PoS share) without exposing its real IP. All MN rewards accrue in KTIP-0015 `rewarddb` (`4.20000000 KRISTA` Period 0 flush threshold; check via `getwalletaccruedrewards`), and `v2.3.1.0` PoSe scoring applies **`-5`** recovery to verified `"KTLQ"` signers & the active signing Coordinator, **`+5`** penalty **ONLY** to a missed primary Coordinator replaced on-chain, and **`0`** penalty to LLMQ non-signers (`nPoseReviveCooldownBlocks = 120` Mainnet).

Start your daemon:
```bash
kristatechd
```

---

## Firewall (UFW) Recommendations

On your core masternode server, block all inbound public P2P traffic and allow SSH strictly from your trusted management IP (outbound connections to your Sentry node remain permitted by `default allow outgoing`):

```bash
# Apply default UFW rules (blocks all unsolicited inbound traffic, including port 27999)
sudo ufw default deny incoming
sudo ufw default allow outgoing

# Allow SSH only from your management IP (replace 1.2.3.4 with your admin IP)
sudo ufw allow from 1.2.3.4 to any port 22 proto tcp comment 'Safe SSH'

# Enable the firewall
sudo ufw enable
```

### Why this setup is secure:
1. Your hidden Masternode server's real IP address is never announced in P2P `addr` messages or on-chain `ProRegTx` service metadata, and unsolicited inbound packets are dropped at both UFW and `listen=0`.
2. Your masternode syncs blocks (and general P2P relay traffic such as `ADAMSOL`), broadcasts PoBLS Coordinator block proposals (`PROPOSEBLOCK`), and co-signs BFT LLMQ quorums (`QUORUMSIGSHARE`) exclusively through your DDoS-protected Sentry relay(s).
3. If a Sentry server is saturated by a volumetric attack, your hidden validator and its signing keys remain completely untouched — you can add or switch `connect=` to another Sentry IP immediately without downtime.
