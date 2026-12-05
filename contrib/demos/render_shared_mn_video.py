#!/usr/bin/env python3
# Copyright (c) 2026 The KristaTech Core Developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Broadcast-grade 1080p showcase video & GIF renderer for KTIP-0013.

Consumes a real JSON transcript emitted by trustless_shared_mn_demo.py and
renders 7 animated 1920x1080 @ 30fps scenes featuring live captured hashes,
on-chain consensus attack rejections, 5-node diagrams, and post-exit proofs.
"""

from __future__ import annotations

import argparse
import functools
import io
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

import cairosvg
from PIL import Image, ImageDraw, ImageFont

_DEMO_DIR = str(Path(__file__).resolve().parent)
if _DEMO_DIR not in sys.path:
    sys.path.insert(0, _DEMO_DIR)

from demo_audio import build_demo_audio_track


REPO_ROOT = Path(__file__).resolve().parents[2]
SVG_LOGO = REPO_ROOT / "src" / "qt" / "kristatech" / "res" / "img" / "img-logo-kristatech.svg"

FONT_SANS_BOLD = "/usr/share/fonts/truetype/NotoSans-Bold.ttf"
FONT_SANS_REG = "/usr/share/fonts/truetype/NotoSans-Regular.ttf"
FONT_MONO_BOLD = "/usr/share/fonts/truetype/Hack-Bold.ttf"
FONT_MONO_REG = "/usr/share/fonts/truetype/Hack-Regular.ttf"

W, H = 1920, 1080
FPS = 30
CROSSFADE_FRAMES = 10  # 0.33s smooth crossfade

# KristaTech design tokens (aligned with Qt Dark Theme)
BG_CANVAS = (11, 17, 32)       # #0B1120
BG_CARD = (19, 27, 46)         # #131B2E
BG_SUBCARD = (15, 23, 42)      # #0F172A
BG_CALLOUT = (24, 38, 66)      # #182642
BORDER_SUBTLE = (42, 60, 97)   # #2A3C61
BORDER_INFO = (46, 71, 117)    # #2E4775
BLUE_PRI = (74, 106, 176)      # #4A6AB0
BLUE_ACCENT = (118, 149, 205)  # #7695CD
BLUE_LIGHT = (168, 193, 238)   # #A8C1EE
SALMON = (245, 137, 124)       # #F5897C
SALMON_LIGHT = (252, 165, 165) # #FCA5A5
ERR_BG = (46, 22, 25)          # #2E1619
ERR_BORDER = (127, 45, 40)     # #7F2D28
MINT = (110, 231, 183)         # #6EE7B7
MINT_BRIGHT = (52, 211, 153)   # #34D399
OK_BG = (14, 43, 36)           # #0E2B24
OK_BORDER = (30, 92, 75)       # #1E5C4B
GOLD = (252, 211, 77)          # #FCD34D
TEXT_MAIN = (241, 245, 249)    # #F1F5F9
TEXT_SEC = (203, 213, 225)     # #CBD5E1
TEXT_MUTED = (148, 163, 184)   # #94A3B8
TEXT_DIM = (100, 116, 139)     # #64748B


def ease_out(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return 1.0 - (1.0 - t) ** 3


def lerp_col(c1: Tuple[int, int, int], c2: Tuple[int, int, int], t: float) -> Tuple[int, int, int]:
    t = max(0.0, min(1.0, t))
    return (
        int(c1[0] + (c2[0] - c1[0]) * t),
        int(c1[1] + (c2[1] - c1[1]) * t),
        int(c1[2] + (c2[2] - c1[2]) * t),
    )


def short_hex(s: str, left: int = 12, right: int = 10) -> str:
    if len(s) <= left + right + 3:
        return s
    return f"{s[:left]}...{s[-right:]}"


def load_cropped_logo(target_height: int) -> Image.Image:
    png_bytes = cairosvg.svg2png(url=str(SVG_LOGO), output_width=560)
    img = Image.open(io.BytesIO(png_bytes)).convert("RGBA")
    bbox = img.getbbox()
    if bbox:
        img = img.crop(bbox)
    aspect = img.width / max(1, img.height)
    new_w = max(1, int(round(target_height * aspect)))
    return img.resize((new_w, target_height), Image.Resampling.LANCZOS)


class Assets:
    def __init__(self) -> None:
        self.sans_title = ImageFont.truetype(FONT_SANS_BOLD, 54)
        self.sans_h1 = ImageFont.truetype(FONT_SANS_BOLD, 38)
        self.sans_h2 = ImageFont.truetype(FONT_SANS_BOLD, 27)
        self.sans_h3 = ImageFont.truetype(FONT_SANS_BOLD, 22)
        self.sans_body = ImageFont.truetype(FONT_SANS_REG, 22)
        self.sans_small = ImageFont.truetype(FONT_SANS_REG, 18)
        self.sans_badge = ImageFont.truetype(FONT_SANS_BOLD, 17)
        self.mono_lg = ImageFont.truetype(FONT_MONO_BOLD, 21)
        self.mono_md = ImageFont.truetype(FONT_MONO_REG, 19)
        self.mono_sm = ImageFont.truetype(FONT_MONO_REG, 16)
        self.logo_lg = load_cropped_logo(112)
        self.logo_sm = load_cropped_logo(34)


def text_size(draw: ImageDraw.ImageDraw, txt: str, font: ImageFont.FreeTypeFont) -> Tuple[int, int]:
    bb = draw.textbbox((0, 0), txt, font=font)
    return bb[2] - bb[0], bb[3] - bb[1]


@functools.lru_cache(maxsize=64)
def _cached_truetype(font_path: str, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(font_path, size)


def fit_title_font(
    draw: ImageDraw.ImageDraw,
    text: str,
    font_path: str,
    start_size: int,
    max_w: int,
    min_size: int = 24,
) -> ImageFont.FreeTypeFont:
    """Scale down a bold title font until the single-line text fits within max_w."""
    size = start_size
    while size > min_size:
        font = _cached_truetype(font_path, size)
        w, _ = text_size(draw, text, font)
        if w <= max_w:
            return font
        size -= 2
    return _cached_truetype(font_path, min_size)


def wrap_text(draw: ImageDraw.ImageDraw, text: str, font: ImageFont.FreeTypeFont, max_w: int) -> List[str]:
    lines: List[str] = []
    for para in text.split("\n"):
        words = para.split(" ")
        cur = ""
        for w in words:
            cand = w if not cur else f"{cur} {w}"
            cw, _ = text_size(draw, cand, font)
            if cw <= max_w:
                cur = cand
            else:
                if cur:
                    lines.append(cur)
                # Break oversized unbroken token (e.g. long hex string) cleanly
                if text_size(draw, w, font)[0] > max_w:
                    chunk = ""
                    for ch in w:
                        if text_size(draw, chunk + ch, font)[0] <= max_w:
                            chunk += ch
                        else:
                            lines.append(chunk)
                            chunk = ch
                    cur = chunk
                else:
                    cur = w
        if cur or para == "":
            lines.append(cur)
    return lines


def draw_wrapped(
    draw: ImageDraw.ImageDraw,
    x: int,
    y: int,
    text: str,
    font: ImageFont.FreeTypeFont,
    fill: Tuple[int, int, int],
    max_w: int,
    line_gap: int = 8,
) -> int:
    lines = wrap_text(draw, text, font, max_w)
    _, lh = text_size(draw, "Ag", font)
    cy = y
    for line in lines:
        draw.text((x, cy), line, font=font, fill=fill)
        cy += lh + line_gap
    return cy


def draw_check_icon(draw: ImageDraw.ImageDraw, cx: int, cy: int, r: int, color: Tuple[int, int, int]) -> None:
    pts = [(cx - int(r * 0.45), cy + int(r * 0.05)), (cx - int(r * 0.12), cy + int(r * 0.40)), (cx + int(r * 0.50), cy - int(r * 0.35))]
    draw.line(pts, fill=color, width=max(2, r // 4), joint="curve")


def draw_cross_icon(draw: ImageDraw.ImageDraw, cx: int, cy: int, r: int, color: Tuple[int, int, int]) -> None:
    d = int(r * 0.40)
    w = max(2, r // 4)
    draw.line([(cx - d, cy - d), (cx + d, cy + d)], fill=color, width=w)
    draw.line([(cx - d, cy + d), (cx + d, cy - d)], fill=color, width=w)


def draw_arrow(
    draw: ImageDraw.ImageDraw,
    x1: int,
    y1: int,
    x2: int,
    y2: int,
    color: Tuple[int, int, int],
    width: int = 3,
    head: int = 11,
) -> None:
    draw.line([(x1, y1), (x2, y2)], fill=color, width=width)
    ang = math.atan2(y2 - y1, x2 - x1)
    p1 = (int(x2 - head * math.cos(ang - 0.45)), int(y2 - head * math.sin(ang - 0.45)))
    p2 = (int(x2 - head * math.cos(ang + 0.45)), int(y2 - head * math.sin(ang + 0.45)))
    draw.polygon([(x2, y2), p1, p2], fill=color)


def draw_pill(
    draw: ImageDraw.ImageDraw,
    x: int,
    y: int,
    text: str,
    font: ImageFont.FreeTypeFont,
    fg: Tuple[int, int, int],
    bg: Tuple[int, int, int],
    border: Tuple[int, int, int],
    pad_x: int = 16,
    pad_y: int = 8,
) -> int:
    bb = draw.textbbox((0, 0), text, font=font)
    tw, th = bb[2] - bb[0], bb[3] - bb[1]
    pw = tw + 2 * pad_x
    ph = th + 2 * pad_y
    draw.rounded_rectangle([x, y, x + pw, y + ph], radius=ph // 2, fill=bg, outline=border, width=2)
    draw.text((x + pad_x - bb[0], y + pad_y - bb[1]), text, font=font, fill=fg)
    return pw


def make_grid_canvas() -> Image.Image:
    base = Image.new("RGB", (W, H), BG_CANVAS)
    draw = ImageDraw.Draw(base)
    # Subtle architectural grid
    for gx in range(0, W, 64):
        draw.line([(gx, 0), (gx, H)], fill=(17, 26, 48), width=1)
    for gy in range(0, H, 64):
        draw.line([(0, gy), (W, gy)], fill=(17, 26, 48), width=1)
    # Subtle top-right & bottom-left ambient steel glow ellipses baked onto RGBA
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for r, alpha in [(420, 12), (280, 18), (160, 24)]:
        gd.ellipse([W - 220 - r, -120 - r, W - 220 + r, -120 + r], fill=(74, 106, 176, alpha))
        gd.ellipse([220 - r, H + 80 - r, 220 + r, H + 80 + r], fill=(118, 149, 205, alpha // 2))
    out = Image.alpha_composite(base.convert("RGBA"), glow).convert("RGB")
    return out


def strings_for(lang: str, tx: Dict[str, Any]) -> Dict[str, Any]:
    vault = tx["stages"]["vault"]
    cofund = tx["stages"]["cofund_psbt"]
    crypto = tx["stages"]["cryptographic_auth"]
    attacks = tx["stages"]["attacks"]
    rescue = tx["stages"]["unilateral_rescue"]
    cpp_e2e = tx["stages"]["cpp_4200_e2e"]

    if lang == "tr":
        return {
            "brand_tag": "KRISTATECH  •  KTIP-0013 REV 3 CANLI DEMO",
            "footer_right": f"v2.4.0.0  •  Protokol {tx.get('protocol_version', 71010)}  •  Canlı 5 Düğüm Regtest + Boost 4,200 KRISTA E2E",
            "steps": ["Özet", "1. Kasa", "2. PSBT", "3. Yönetim", "4. Saldırılar", "5. Kurtarma", "Sonuç"],
            # Scene 1
            "s1_eyebrow": "Emanetsiz Paylaşımlı Masternode Protokolü  (v2.4.0.0)",
            "s1_title": "Birbirine Güvenmeyen 5 Kişi. 1 Ortak Masternode. Sıfır Emanet Riski.",
            "s1_sub": "KRISTA, Bitcoin OP_CTV (BIP-119) + MuSig2 (BIP-327) + Taproot ve rewarddb ile klasik paylaşımlı MN dolandırıcılıklarını ve çoğunluk gaspını protokol düzeyinde imkansız kılar.",
            "s1_left_h": "Eski Paylaşımlı MN Havuzları",
            "s1_left_pts": [
                "Tek operatör veya emanetçi 4,200 KRISTA anaparayı tutar",
                "Rug-pull / exit scam veya sunucu hack'inde tüm fonlar gider",
                "M < N çoğunluk anlaşarak adresi veya fonu ele geçirebilir",
                "Ödül dağıtımı manuel/güvene dayalı; uyuşmazlıkta çözüm yok",
            ],
            "s1_right_h": "KristaTech KTIP-0013 Emanetsiz Kasa",
            "s1_right_pts": [
                "5 bağımsız cüzdan kendi anahtarını tutar; key paylaşımı SIFIR",
                "M-of-N yönetici oyu ile bile anapara asla çalınamaz (OP_FALSE)",
                "4 ortak kaybolsa bile tek kişi OP_CTV ile payını geri alır",
                "Değişmez 5'li ödül payı (rewarddb) blok 1'den itibaren kesin",
            ],
            # Scene 2
            "s2_title": "Adım 1 — 5 Bağımsız Cüzdan ve Taproot Kasa Mimarisi",
            "s2_sub": "Her katılımcı anahtarını kendi düğümünde yerel üretir (Mainnet: %20 x 5 = 4,200 KRISTA | Canlı Regtest Demo: 1,000 KRISTA).",
            "s2_key_local": "Anahtar Yerel",
            "s2_vault_title": "Taproot Çıktısı: OP_1 <32B Q> (Tümüyle Doğrulanmış)",
            "s2_path_p": "Key-Path P = MuSig2(pk_1..pk_5): 5/5 anlaşırsa anında 64B Schnorr çıkış & kayıt",
            "s2_path_l0": "Leaf 0 (0xc0): <csv_lock> CSV DROP <H_ctv> CTV DROP 1-of-5 CHECKSIGADD (Tek Taraflı İade)",
            "s2_path_l1": "Leaf 1 (0xc0): OP_FALSE OP_IF \"KTPROTX\" 3 pk_1..pk_5 OP_ENDIF OP_FALSE (Harcanamaz Yönetim)",
            "s2_verified_5": "5 / 5 düğümde birebir eşleşen Taproot Kasası ve OP_CTV şablonu doğrulandı:",
            # Scene 3
            "s3_title": "Adım 2 — Atomik 5 Cüzdanlı BIP-371 PSBT Fonlama ve 5/5 MuSig2",
            "s3_sub": "Her cüzdan YALNIZCA kendi girdisini yerel imzalar. Tek atomik işlemle 5 girdi tek Taproot kasasına kilitlenir.",
            "s3_term_title": "CANLI ÇIKTI: ATOMİK PSBT & 5-OF-5 MUSIG2 & CProRegTx v3",
            "s3_bullets_h": "Protokol Garantileri",
            "s3_bullets": [
                ("5/5 Yerel PSBT İmza", "Alice..Eve yalnızca kendi UTXO'sunu imzalar (private key çıkmaz)."),
                ("Tek Seferlik SecNonce", "MuSig2 her imzada bellekteki secnonce'ı anında sıfırlar."),
                ("Değişmez vPayees", "Kayıt anında rewarddb içine 5 x 2,000 bps (%20) kazınır."),
                ("Sıfır UTXO Şişmesi", "Paylaşımlı ödüller zincir durumunu şişirmeden rewarddb'de birikir."),
            ],
            # Scene 4
            "s4_title": "Adım 3 — Çoğunluk Hırsızlığı Olmadan 3/5 Operatör Güncelleme",
            "s4_sub": "Dave ve Eve çevrimdışı olsa bile Alice, Bob ve Carol VPS operatör BLS anahtarını yenileyebilir — anaparaya dokunamazlar.",
            "s4_signed_badge": "SCHNORR İMZALANDI",
            "s4_silent_badge": "SESSİZ / OFFLINE",
            "s4_sec_h": "Neden M < N Çoğunluk Anaparayı Çalamaz?",
            "s4_sec_lines": [
                "1) Leaf 1 (KTPROTX) sonunda OP_FALSE bulunduğu için UTXO harcamada HER ZAMAN başarısız olur.",
                "2) ProUpRegTx v3 ile pay sahipleri (vPayees) asla değiştirilemez; yalnızca VPS operatör BLS ve oy anahtarı güncellenebilir.",
                "3) Bu işlem 3/5 onayı ile gerçekleşir, fonlar Taproot UTXO'da güvende kalır.",
            ],
            "s4_rpc_ok": f"sharedmn sign_protx_leaf  ->  signedCount: {crypto['ktprotx_signed_count']}/{crypto['ktprotx_threshold']}  |  complete: true",
            # Scene 5
            "s5_title": "Adım 4 — Canlı Zincir Üstü Saldırı Testleri (İkisi de Reddedildi)",
            "s5_sub": "Aynı canlı kristatechd Regtest ağı üzerinde Eve tarafından denenen 2 gerçek saldırı senaryosunun konsensüs yanıtı:",
            "s5_atk_a_h": "SALDIRI A: Zaman Kilidi Dolmadan Erken Çıkış",
            "s5_atk_a_desc": "Eve, kasa onaylandıktan hemen sonra (1 onay < csv_lock=10; Mainnet'te 43,200 blok ~15 gün) çıkış işlemini yayınlamayı dener.",
            "s5_atk_a_verdict": "ZİNCİR TARAFINDAN REDDEDİLDİ (BIP-68 CSV Koruması)",
            "s5_atk_b_h": "SALDIRI B: Çıkış Tutarını 1 Satoshi Değiştirme",
            "s5_atk_b_desc": f"Zaman kilidi açıldıktan sonra Eve geçerli imzalı çıkış işleminde vout[0] değerini {attacks['attack_b_ctv_tamper']['orig_vout0_sat']} -> {attacks['attack_b_ctv_tamper']['tampered_vout0_sat']} sat (-1 sat) yapar.",
            "s5_atk_b_verdict": "KONSENSÜS TARAFINDAN REDDEDİLDİ (OP_CTV Sabit Çıktı Kilidi)",
            # Scene 6
            "s6_title": "Adım 5 — Felaket Senaryosu: 4 Ortak Kaybolur, Eve Tek Başına İade Alır",
            "s6_sub": "Alice, Bob, Carol ve Dave süreçleri TAMAMEN durdurulur (stop RPC). Yalnızca Eve canlı kalır ve 1-of-5 OP_CTV çıkışını yayınlar.",
            "s6_offline": "DURDURULDU / OFFLINE",
            "s6_rescuer": "CANLI KURTARICI (1-OF-5)",
            "s6_tbl_h": "Cüzdan Doğrulama — Her Ortak Kendi Payını Tam Aldı",
            "s6_col_node": "Düğüm",
            "s6_col_addr": "Bech32 İade Adresi",
            "s6_col_share": "Pay",
            "s6_col_rec": "Gerçek Alınan İade",
            # Scene 7
            "s7_title": "Sonuç: Gerçek Bitcoin-Seviyesi Emanetsiz Paylaşımlı Masternode",
            "s7_sub": "Kağıt üzerinde vaat değil — v2.4.0.0 Mainnet/Regtest kodunda çalışan, saldırı testlerinden geçmiş tam protokol.",
            "s7_pills": [
                "0 Premine  •  210M Hard Cap",
                "OP_CTV (BIP-119) + MuSig2 (BIP-327)",
                "KTIP-0015 rewarddb + KTIP-0016 45/35/20",
            ],
            "s7_cta_h": "Kendi Makinenizde 11 Saniyede Doğrulayın:",
            "s7_cta_sub": f"Boost 4,200 KRISTA E2E ({cpp_e2e.get('duration_sec', 0.2)}s): src/test/test_kristatech --run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e",
            "s7_docs": "Rehber: doc/Trustless_Shared_Masternode_Demo_TR.md  •  KristaTech (KRISTA)",
        }

    return {
        "brand_tag": "KRISTATECH  •  KTIP-0013 REV 3 LIVE DEMO",
        "footer_right": f"v2.4.0.0  •  Protocol {tx.get('protocol_version', 71010)}  •  Live 5-Node Regtest + Boost 4,200 KRISTA E2E",
        "steps": ["Overview", "1. Vault", "2. PSBT", "3. Admin", "4. Attacks", "5. Rescue", "Summary"],
        # Scene 1
        "s1_eyebrow": "Trustless Shared Masternode Protocol  (v2.4.0.0)",
        "s1_title": "5 Strangers. 1 Shared Masternode. Zero Custody Risk.",
        "s1_sub": "KRISTA combines Bitcoin OP_CTV (BIP-119) + MuSig2 (BIP-327) + Taproot and rewarddb to eliminate custodial pool rugs and majority hostage attacks by consensus.",
        "s1_left_h": "Legacy Shared MN Pools",
        "s1_left_pts": [
            "Single pool operator or website holds 4,200 KRISTA collateral",
            "Exit scams or VPS breaches drain 100% of co-owner funds",
            "Colluding M-of-N majority can seize or hijack principal",
            "Manual reward forwarding; zero recourse if operator disappears",
        ],
        "s1_right_h": "KristaTech KTIP-0013 Trustless Vault",
        "s1_right_pts": [
            "5 independent wallets hold their own keys; ZERO key sharing",
            "Even M-of-N quorum CANNOT spend principal (Leaf 1 -> OP_FALSE)",
            "Any 1 co-owner unilaterally refunds ALL 5 via OP_CTV + CSV",
            "Immutable 5-way reward splits accrued directly in rewarddb",
        ],
        # Scene 2
        "s2_title": "Step 1 — 5 Independent Wallets & Taproot Vault Topology",
        "s2_sub": "Each node generates its own Bech32 keys locally (Mainnet: 20% x 5 = 4,200 KRISTA | Live Regtest Demo: 1,000 KRISTA).",
        "s2_key_local": "Local Key Only",
        "s2_vault_title": "Taproot Output: OP_1 <32B Q> (Verified on All 5 Nodes)",
        "s2_path_p": "Key-Path P = MuSig2(pk_1..pk_5): 5-of-5 compact 64B Schnorr cooperative exit & registration",
        "s2_path_l0": "Leaf 0 (0xc0): <csv_lock> CSV DROP <H_ctv> CTV DROP 1-of-5 CHECKSIGADD (Unilateral Refund)",
        "s2_path_l1": "Leaf 1 (0xc0): OP_FALSE OP_IF \"KTPROTX\" 3 pk_1..pk_5 OP_ENDIF OP_FALSE (Unspendable Admin)",
        "s2_verified_5": "5 / 5 independent daemons derived the exact same Taproot Vault & OP_CTV template:",
        # Scene 3
        "s3_title": "Step 2 — Atomic 5-Wallet BIP-371 PSBT Co-Funding & 5-of-5 MuSig2",
        "s3_sub": "Each wallet signs ONLY its own funding UTXO. All 5 inputs lock atomically into one Taproot Masternode vault.",
        "s3_term_title": "LIVE TRANSCRIPT: ATOMIC PSBT + 5-OF-5 MUSIG2 + CProRegTx v3",
        "s3_bullets_h": "Protocol Invariants",
        "s3_bullets": [
            ("Zero Shared Private Keys", "Each node signs only its slice via walletprocesspsbt."),
            ("Single-Use SecNonce", "MuSig2 zeroes RAM secNonce immediately inside PartialSign."),
            ("Immutable vPayees", "5 x 2,000 bps (20.0%) locked on-chain at ProRegTx v3."),
            ("Zero UTXO Bloat", "Shared MN rewards accrue in KTIP-0015 rewarddb cleanly."),
        ],
        # Scene 4
        "s4_title": "Step 3 — 3-of-5 Operator Rotation Without Custody Risk",
        "s4_sub": "Even if Dave and Eve go silent, Alice, Bob & Carol rotate the VPS operator BLS key — without ever touching collateral.",
        "s4_signed_badge": "SCHNORR SIGNED",
        "s4_silent_badge": "SILENT / OFFLINE",
        "s4_sec_h": "Why an M < N Majority Can NEVER Steal Funds",
        "s4_sec_lines": [
            "1) Leaf 1 (KTPROTX) ends in OP_FALSE: any UTXO spend via Leaf 1 fails unconditionally (SCRIPT_ERR_EVAL_FALSE).",
            "2) CProUpRegTx v3 can only rotate VPS blsPubKeyOperator & voting address; immutable vPayees cannot be altered.",
            "3) Consensus rejects M < N for initial ProReg, yet permits 3-of-5 operational recovery cleanly.",
        ],
        "s4_rpc_ok": f"sharedmn sign_protx_leaf  ->  signedCount: {crypto['ktprotx_signed_count']}/{crypto['ktprotx_threshold']}  |  complete: true",
        # Scene 5
        "s5_title": "Step 4 — Live Consensus Attack Proofs (Both Rejected On-Chain)",
        "s5_sub": "Two live exploit attempts broadcast by Eve against the running kristatechd Regtest chain and blocked by consensus:",
        "s5_atk_a_h": "ATTACK A: Premature Exit Before Relative CSV Timelock",
        "s5_atk_a_desc": "Eve attempts to broadcast the signed exit tx immediately at 1 confirmation (< csv_lock=10 blocks; Mainnet default 43,200 ~15d).",
        "s5_atk_a_verdict": "REJECTED BY MEMPOOL & CONSENSUS (BIP-68 CSV Active)",
        "s5_atk_b_h": "ATTACK B: Tampering Exit Output by Just 1 Satoshi",
        "s5_atk_b_desc": f"After csv_lock expires, Eve alters vout[0].nValue in the signed tx from {attacks['attack_b_ctv_tamper']['orig_vout0_sat']} -> {attacks['attack_b_ctv_tamper']['tampered_vout0_sat']} sat (-1 sat).",
        "s5_atk_b_verdict": "REJECTED BY CONSENSUS (OP_CHECKTEMPLATEVERIFY Covenant)",
        # Scene 6
        "s6_title": "Step 5 — Catastrophe: 4 Co-Owners Vanish, Eve Rescues All 5",
        "s6_sub": "Alice, Bob, Carol & Dave daemons are completely stopped. Only Eve stays online and executes the 1-of-5 OP_CTV refund.",
        "s6_offline": "STOPPED / OFFLINE",
        "s6_rescuer": "LONE SURVIVOR (1-OF-5)",
        "s6_tbl_h": "Live 5-Wallet Verification — Every Co-Owner Paid Automatically",
        "s6_col_node": "Node",
        "s6_col_addr": "Bech32 Refund Address",
        "s6_col_share": "Share",
        "s6_col_rec": "Verified Received",
        # Scene 7
        "s7_title": "KristaTech KTIP-0013: True Bitcoin-Grade Trustless Shared Masternodes",
        "s7_sub": "Not slideware — live verified on 5 independent kristatechd v2.4.0.0 daemons + 4,200 KRISTA CProRegTx v3 Boost E2E.",
        "s7_pills": [
            "0 Premine  •  210M Hard Cap",
            "OP_CTV (BIP-119) + MuSig2 (BIP-327)",
            "KTIP-0015 rewarddb + KTIP-0016 45/35/20",
        ],
        "s7_cta_h": "Reproduce Live in ~11 Seconds:",
        "s7_cta_sub": f"4,200 KRISTA Boost E2E ({cpp_e2e.get('duration_sec', 0.2)}s): src/test/test_kristatech --run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e",
        "s7_docs": "Docs: doc/Trustless_Shared_Masternode_Demo.md  •  KristaTech (KRISTA)",
    }


def draw_chrome(img: Image.Image, assets: Assets, st: Dict[str, Any], scene_idx: int, global_prog: float) -> None:
    d = ImageDraw.Draw(img)
    # Header bar
    d.rectangle([0, 0, W, 86], fill=(13, 20, 38))
    d.line([(0, 86), (W, 86)], fill=BORDER_SUBTLE, width=2)
    img.paste(assets.logo_sm, (56, 26), assets.logo_sm)
    d.text((56 + assets.logo_sm.width + 16, 31), st["brand_tag"], font=assets.sans_badge, fill=BLUE_LIGHT)

    # Step pills on right
    rx = W - 56
    for idx in range(len(st["steps"]) - 1, -1, -1):
        label = st["steps"][idx]
        bb = d.textbbox((0, 0), label, font=assets.sans_badge)
        tw, th = bb[2] - bb[0], bb[3] - bb[1]
        pw = tw + 24
        ph = 32
        x0 = rx - pw
        y0 = 27
        if idx == scene_idx:
            bg, fg, brd = BLUE_PRI, (255, 255, 255), BLUE_ACCENT
        elif idx < scene_idx:
            bg, fg, brd = OK_BG, MINT, OK_BORDER
        else:
            bg, fg, brd = BG_SUBCARD, TEXT_MUTED, BORDER_SUBTLE
        d.rounded_rectangle([x0, y0, x0 + pw, y0 + ph], radius=16, fill=bg, outline=brd, width=1)
        d.text((x0 + (pw - tw) // 2 - bb[0], y0 + (ph - th) // 2 - bb[1]), label, font=assets.sans_badge, fill=fg)
        rx = x0 - 10

    # Footer bar + animated progress bar
    d.rectangle([0, H - 54, W, H], fill=(13, 20, 38))
    d.line([(0, H - 54), (W, H - 54)], fill=BORDER_SUBTLE, width=1)
    d.text((56, H - 39), "KristaTech (KRISTA)  •  KTIP-0013 Rev 3", font=assets.sans_small, fill=TEXT_MUTED)
    rw, _ = text_size(d, st["footer_right"], assets.sans_small)
    d.text((W - 56 - rw, H - 39), st["footer_right"], font=assets.sans_small, fill=TEXT_MUTED)
    # Bottom timeline track
    d.rectangle([0, H - 6, W, H], fill=BG_SUBCARD)
    d.rectangle([0, H - 6, max(4, int(W * global_prog)), H], fill=BLUE_ACCENT)


def render_scene_1(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)

    # Top hero with logo centered
    ly = 112
    img.paste(assets.logo_lg, ((W - assets.logo_lg.width) // 2, ly), assets.logo_lg)

    ew, _ = text_size(d, st["s1_eyebrow"], assets.sans_h3)
    d.text(((W - ew) // 2, ly + assets.logo_lg.height + 18), st["s1_eyebrow"], font=assets.sans_h3, fill=BLUE_ACCENT)

    title_font = fit_title_font(d, st["s1_title"], FONT_SANS_BOLD, 54, W - 180)
    tw, _ = text_size(d, st["s1_title"], title_font)
    d.text(((W - tw) // 2, ly + assets.logo_lg.height + 54), st["s1_title"], font=title_font, fill=TEXT_MAIN)

    sub_lines = wrap_text(d, st["s1_sub"], assets.sans_body, 1460)
    sy = ly + assets.logo_lg.height + 132
    for line in sub_lines:
        lw, _ = text_size(d, line, assets.sans_body)
        d.text(((W - lw) // 2, sy), line, font=assets.sans_body, fill=TEXT_SEC)
        sy += 32

    # Two comparison cards
    card_y = 472
    card_h = 468
    card_w = 816
    left_x = 112
    right_x = W - 112 - card_w

    # Left card (Legacy)
    if lt > 0.12:
        d.rounded_rectangle([left_x, card_y, left_x + card_w, card_y + card_h], radius=16, fill=BG_CARD, outline=ERR_BORDER, width=2)
        d.rounded_rectangle([left_x, card_y, left_x + card_w, card_y + 62], radius=16, fill=ERR_BG)
        d.rectangle([left_x, card_y + 44, left_x + card_w, card_y + 62], fill=ERR_BG)
        d.line([(left_x, card_y + 62), (left_x + card_w, card_y + 62)], fill=ERR_BORDER, width=1)
        d.text((left_x + 28, card_y + 17), st["s1_left_h"], font=assets.sans_h2, fill=SALMON_LIGHT)
        for i, pt in enumerate(st["s1_left_pts"]):
            if lt < 0.18 + i * 0.12:
                continue
            iy = card_y + 92 + i * 90
            d.ellipse([left_x + 28, iy + 2, left_x + 56, iy + 30], fill=ERR_BG, outline=SALMON, width=2)
            draw_cross_icon(d, left_x + 42, iy + 16, 13, SALMON_LIGHT)
            draw_wrapped(d, left_x + 74, iy, pt, assets.sans_body, TEXT_SEC, card_w - 102, 6)

    # Right card (KristaTech KTIP-0013)
    if lt > 0.20:
        d.rounded_rectangle([right_x, card_y, right_x + card_w, card_y + card_h], radius=16, fill=BG_CARD, outline=BORDER_INFO, width=2)
        d.rounded_rectangle([right_x, card_y, right_x + card_w, card_y + 62], radius=16, fill=BG_CALLOUT)
        d.rectangle([right_x, card_y + 44, right_x + card_w, card_y + 62], fill=BG_CALLOUT)
        d.line([(right_x, card_y + 62), (right_x + card_w, card_y + 62)], fill=BORDER_INFO, width=1)
        d.text((right_x + 28, card_y + 17), st["s1_right_h"], font=assets.sans_h2, fill=BLUE_LIGHT)
        for i, pt in enumerate(st["s1_right_pts"]):
            if lt < 0.28 + i * 0.12:
                continue
            iy = card_y + 92 + i * 90
            d.ellipse([right_x + 28, iy + 2, right_x + 56, iy + 30], fill=OK_BG, outline=MINT_BRIGHT, width=2)
            draw_check_icon(d, right_x + 42, iy + 16, 13, MINT)
            draw_wrapped(d, right_x + 74, iy, pt, assets.sans_body, TEXT_MAIN, card_w - 102, 6)

    return img


def render_scene_header(d: ImageDraw.ImageDraw, assets: Assets, title: str, subtitle: str) -> None:
    d.text((88, 114), title, font=assets.sans_h1, fill=TEXT_MAIN)
    d.text((88, 166), subtitle, font=assets.sans_body, fill=TEXT_MUTED)


def render_scene_2(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)
    render_scene_header(d, assets, st["s2_title"], st["s2_sub"])

    owners = tx["participants"]
    vault = tx["stages"]["vault"]

    # 5 participant boxes on left column
    nx = 88
    nw = 530
    nh = 104
    for i, o in enumerate(owners):
        ny = 232 + i * 124
        active = lt >= i * 0.08
        brd = BLUE_ACCENT if active else BORDER_SUBTLE
        d.rounded_rectangle([nx, ny, nx + nw, ny + nh], radius=12, fill=BG_CARD, outline=brd, width=2)
        d.text((nx + 20, ny + 14), f"{o['label']}  •  20% (2,000 bps)", font=assets.sans_h3, fill=TEXT_MAIN)
        kw = text_size(d, st["s2_key_local"], assets.sans_badge)[0] + 24
        draw_pill(d, nx + nw - kw - 16, ny + 11, st["s2_key_local"], assets.sans_badge, MINT, OK_BG, OK_BORDER, 12, 6)
        d.text((nx + 20, ny + 52), f"pk: {short_hex(o['pubkey'], 14, 12)}", font=assets.mono_sm, fill=TEXT_SEC)
        d.text((nx + 20, ny + 76), f"to: {short_hex(o['payout_address'], 18, 12)}", font=assets.mono_sm, fill=TEXT_MUTED)
        if lt >= 0.35:
            draw_arrow(d, nx + nw + 8, ny + nh // 2, 742, 490, BLUE_ACCENT, width=3)

    # Central Taproot Vault card on right
    vx, vy, vw, vh = 754, 232, 1078, 594
    d.rounded_rectangle([vx, vy, vx + vw, vy + vh], radius=16, fill=BG_CARD, outline=BLUE_ACCENT, width=2)
    d.rounded_rectangle([vx, vy, vx + vw, vy + 64], radius=16, fill=BG_CALLOUT)
    d.rectangle([vx, vy + 46, vx + vw, vy + 64], fill=BG_CALLOUT)
    d.line([(vx, vy + 64), (vx + vw, vy + 64)], fill=BORDER_INFO, width=1)
    d.text((vx + 26, vy + 18), st["s2_vault_title"], font=assets.sans_h2, fill=BLUE_LIGHT)

    paths = [
        (BLUE_LIGHT, BG_CALLOUT, BORDER_INFO, "Key-Path (MuSig2)", st["s2_path_p"], 0.30),
        (MINT, OK_BG, OK_BORDER, "Leaf 0 (OP_CTV + CSV)", st["s2_path_l0"], 0.45),
        (GOLD, (43, 33, 14), (146, 64, 14), "Leaf 1 (KTPROTX)", st["s2_path_l1"], 0.60),
    ]
    py = vy + 90
    for fg, pbg, pbrd, badge, desc, trig in paths:
        if lt >= trig:
            d.rounded_rectangle([vx + 26, py, vx + vw - 26, py + 124], radius=12, fill=BG_SUBCARD, outline=pbrd, width=2)
            draw_pill(d, vx + 44, py + 16, badge, assets.sans_badge, fg, pbg, pbrd, 14, 7)
            draw_wrapped(d, vx + 44, py + 58, desc, assets.mono_md, TEXT_MAIN, vw - 104, 6)
        py += 144

    # Live verification footer box inside vault
    if lt >= 0.72:
        d.text((vx + 26, vy + 528), st["s2_verified_5"], font=assets.sans_h3, fill=MINT)

    # Bottom verified address bar
    if lt >= 0.72:
        bx, by, bw, bh = 88, 862, W - 176, 128
        d.rounded_rectangle([bx, by, bx + bw, by + bh], radius=12, fill=BG_SUBCARD, outline=OK_BORDER, width=2)
        d.text((bx + 24, by + 18), f"Taproot Vault : {vault['taproot_address']}", font=assets.mono_lg, fill=MINT)
        d.text((bx + 24, by + 54), f"ownerPubKey   : {vault['owner_pubkey']}", font=assets.mono_md, fill=BLUE_LIGHT)
        d.text((bx + 24, by + 86), f"OP_CTV H_ctv  : {vault['ctv_refund_hash']}", font=assets.mono_md, fill=TEXT_SEC)

    return img


def render_scene_3(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)
    render_scene_header(d, assets, st["s3_title"], st["s3_sub"])

    cofund = tx["stages"]["cofund_psbt"]
    crypto = tx["stages"]["cryptographic_auth"]

    # Left terminal showing live PSBT + MuSig2 + ProReg
    tx0, ty0, tw, th = 88, 232, 1120, 748
    d.rounded_rectangle([tx0, ty0, tx0 + tw, ty0 + th], radius=14, fill=(9, 14, 27), outline=BORDER_INFO, width=2)
    d.rounded_rectangle([tx0, ty0, tx0 + tw, ty0 + 50], radius=14, fill=BG_CALLOUT)
    d.rectangle([tx0, ty0 + 34, tx0 + tw, ty0 + 50], fill=BG_CALLOUT)
    d.line([(tx0, ty0 + 50), (tx0 + tw, ty0 + 50)], fill=BORDER_INFO, width=1)
    d.text((tx0 + 22, ty0 + 13), st["s3_term_title"], font=assets.sans_badge, fill=BLUE_LIGHT)

    term_lines = [
        (0.05, "$ createpsbt [5 inputs] {ktrt1p...vault: 1000.0} -> utxoupdatepsbt", TEXT_SEC),
        (0.14, "  [Alice] walletprocesspsbt -> signed vin[0] (200.05 KRISTA)", MINT),
        (0.21, "  [Bob]   walletprocesspsbt -> signed vin[1] (200.05 KRISTA)", MINT),
        (0.28, "  [Carol] walletprocesspsbt -> signed vin[2] (200.05 KRISTA)", MINT),
        (0.35, "  [Dave]  walletprocesspsbt -> signed vin[3] (200.05 KRISTA)", MINT),
        (0.42, "  [Eve]   walletprocesspsbt -> signed vin[4] (200.05 KRISTA)", MINT),
        (0.50, "$ combinepsbt -> finalizepsbt -> sendrawtransaction", TEXT_SEC),
        (0.57, f"  OK Block #{cofund['confirmed_height']} | Vault TxID: {short_hex(cofund['collateral_txid'], 18, 14)}:{cofund['collateral_vout']}", BLUE_LIGHT),
        (0.66, "", TEXT_MUTED),
        (0.66, "$ musig2 nonce_gen (5 nodes) -> partial_sign -> aggregate", TEXT_SEC),
        (0.74, f"  OK 64B Schnorr Sig: {short_hex(crypto['musig2_schnorr_sig'], 22, 16)} (valid: true)", MINT),
        (0.82, "$ protx register_shared <colTx:0> ... vPayees=[5 x 2000 bps]", TEXT_SEC),
        (0.90, "  OK KTDIP3 v3 active in evodb + 5-way rewarddb payouts locked", GOLD),
    ]
    ly = ty0 + 74
    for trig, line, col in term_lines:
        if line == "":
            ly += 14
            continue
        if lt >= trig:
            d.text((tx0 + 24, ly), line, font=assets.mono_md, fill=col)
        ly += 48

    # Right invariants panel
    rx, ry, rw, rh = 1236, 232, 596, 748
    d.rounded_rectangle([rx, ry, rx + rw, ry + rh], radius=14, fill=BG_CARD, outline=BORDER_SUBTLE, width=2)
    d.text((rx + 26, ry + 26), st["s3_bullets_h"], font=assets.sans_h2, fill=TEXT_MAIN)
    d.line([(rx + 26, ry + 70), (rx + rw - 26, ry + 70)], fill=BORDER_SUBTLE, width=1)

    by = ry + 96
    for idx, (bh, bdesc) in enumerate(st["s3_bullets"]):
        if lt >= 0.15 + idx * 0.18:
            d.rounded_rectangle([rx + 26, by, rx + rw - 26, by + 136], radius=12, fill=BG_SUBCARD, outline=BORDER_INFO, width=1)
            draw_check_icon(d, rx + 50, by + 30, 14, MINT)
            d.text((rx + 74, by + 16), bh, font=assets.sans_h3, fill=BLUE_LIGHT)
            draw_wrapped(d, rx + 42, by + 56, bdesc, assets.sans_small, TEXT_SEC, rw - 92, 6)
        by += 156

    return img


def render_scene_4(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)
    render_scene_header(d, assets, st["s4_title"], st["s4_sub"])

    owners = tx["participants"]
    # Top row: 5 participant cards (first 3 green signed, last 2 muted silent)
    cw = 328
    gap = 26
    x0 = 88
    cy = 242
    ch = 188
    for i, o in enumerate(owners):
        x = x0 + i * (cw + gap)
        is_signer = i < 3
        signed = is_signer and (lt >= 0.15 + i * 0.14)
        if signed:
            brd, fill_c = OK_BORDER, OK_BG
            badge_txt, bfg, bbg, bbrd = st["s4_signed_badge"], MINT, OK_BG, OK_BORDER
        elif not is_signer:
            brd, fill_c = BORDER_SUBTLE, BG_SUBCARD
            badge_txt, bfg, bbg, bbrd = st["s4_silent_badge"], TEXT_MUTED, BG_SUBCARD, BORDER_SUBTLE
        else:
            brd, fill_c = BORDER_SUBTLE, BG_CARD
            badge_txt, bfg, bbg, bbrd = "READY", BLUE_LIGHT, BG_CALLOUT, BORDER_INFO

        d.rounded_rectangle([x, cy, x + cw, cy + ch], radius=14, fill=fill_c if is_signer else BG_SUBCARD, outline=brd, width=2)
        d.text((x + 20, cy + 18), f"{o['label']} ({i+1}/5)", font=assets.sans_h2, fill=TEXT_MAIN if is_signer else TEXT_MUTED)
        draw_pill(d, x + 20, cy + 68, badge_txt, assets.sans_badge, bfg, bbg, bbrd, 12, 7)
        d.text((x + 20, cy + 128), short_hex(o["pubkey"], 10, 8), font=assets.mono_sm, fill=TEXT_SEC if is_signer else TEXT_DIM)
        if signed:
            draw_arrow(d, x + cw // 2, cy + ch + 8, W // 2, 504, MINT_BRIGHT, width=3)

    # Bottom security proof panel
    px, py, pw, ph = 88, 514, W - 176, 466
    d.rounded_rectangle([px, py, px + pw, py + ph], radius=16, fill=BG_CARD, outline=BORDER_INFO, width=2)
    d.rounded_rectangle([px, py, px + pw, py + 62], radius=16, fill=BG_CALLOUT)
    d.rectangle([px, py + 44, px + pw, py + 62], fill=BG_CALLOUT)
    d.line([(px, py + 62), (px + pw, py + 62)], fill=BORDER_INFO, width=1)
    d.text((px + 28, py + 17), st["s4_sec_h"], font=assets.sans_h2, fill=BLUE_LIGHT)

    ly = py + 88
    for idx, line in enumerate(st["s4_sec_lines"]):
        if lt >= 0.45 + idx * 0.14:
            draw_check_icon(d, px + 44, ly + 15, 13, MINT)
            ly = draw_wrapped(d, px + 72, ly, line, assets.sans_body, TEXT_MAIN, pw - 110, 8) + 18

    if lt >= 0.78:
        d.rounded_rectangle([px + 28, py + ph - 82, px + pw - 28, py + ph - 22], radius=10, fill=OK_BG, outline=OK_BORDER, width=2)
        d.text((px + 50, py + ph - 64), st["s4_rpc_ok"], font=assets.mono_lg, fill=MINT)

    return img


def render_scene_5(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)
    render_scene_header(d, assets, st["s5_title"], st["s5_sub"])

    atk_a = tx["stages"]["attacks"]["attack_a_early_csv"]
    atk_b = tx["stages"]["attacks"]["attack_b_ctv_tamper"]

    cards = [
        {
            "x": 88,
            "trig": 0.10,
            "verdict_trig": 0.36,
            "head": st["s5_atk_a_h"],
            "desc": st["s5_atk_a_desc"],
            "cmd": "$ sharedmn build_ctv_exit ... -> sendrawtransaction <hex>",
            "err": atk_a["error"],
            "verdict": st["s5_atk_a_verdict"],
        },
        {
            "x": 980,
            "trig": 0.45,
            "verdict_trig": 0.70,
            "head": st["s5_atk_b_h"],
            "desc": st["s5_atk_b_desc"],
            "cmd": "$ sendrawtransaction <vout0_tampered_minus_1_sat_hex>",
            "err": atk_b["error"],
            "verdict": st["s5_atk_b_verdict"],
        },
    ]

    cw = 852
    cy = 244
    ch = 720
    for c in cards:
        cx = c["x"]
        if lt < c["trig"]:
            continue
        d.rounded_rectangle([cx, cy, cx + cw, cy + ch], radius=16, fill=BG_CARD, outline=ERR_BORDER, width=2)
        d.rounded_rectangle([cx, cy, cx + cw, cy + 68], radius=16, fill=ERR_BG)
        d.rectangle([cx, cy + 48, cx + cw, cy + 68], fill=ERR_BG)
        d.line([(cx, cy + 68), (cx + cw, cy + 68)], fill=ERR_BORDER, width=1)
        draw_cross_icon(d, cx + 38, cy + 34, 15, SALMON_LIGHT)
        d.text((cx + 66, cy + 19), c["head"], font=assets.sans_h2, fill=SALMON_LIGHT)

        next_y = draw_wrapped(d, cx + 28, cy + 94, c["desc"], assets.sans_body, TEXT_SEC, cw - 56, 8)
        ty = max(next_y + 24, cy + 230)
        d.rounded_rectangle([cx + 28, ty, cx + cw - 28, ty + 284], radius=12, fill=(9, 14, 27), outline=BORDER_SUBTLE, width=1)
        d.text((cx + 48, ty + 24), c["cmd"], font=assets.mono_md, fill=TEXT_MUTED)
        if lt >= c["verdict_trig"]:
            d.text((cx + 48, ty + 84), "RPC ERROR:", font=assets.sans_badge, fill=SALMON)
            draw_wrapped(d, cx + 48, ty + 118, c["err"], assets.mono_lg, SALMON_LIGHT, cw - 120, 8)

            d.rounded_rectangle([cx + 28, cy + ch - 110, cx + cw - 28, cy + ch - 28], radius=12, fill=ERR_BG, outline=SALMON, width=2)
            draw_check_icon(d, cx + 58, cy + ch - 69, 15, MINT)
            d.text((cx + 88, cy + ch - 82), c["verdict"], font=assets.sans_h3, fill=MINT)

    return img


def render_scene_6(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)
    render_scene_header(d, assets, st["s6_title"], st["s6_sub"])

    rescue = tx["stages"]["unilateral_rescue"]
    refunds = rescue["refunds"]

    # Top row: 4 stopped + 1 Eve rescuer
    cw = 328
    gap = 26
    x0 = 88
    cy = 232
    ch = 138
    for i, r in enumerate(refunds):
        x = x0 + i * (cw + gap)
        is_eve = (r["name"].lower() == "eve")
        down = (not is_eve) and (lt >= 0.08)
        if is_eve:
            brd, bgc = MINT_BRIGHT, OK_BG
            badge, bfg, bbg, bbrd = st["s6_rescuer"], MINT, OK_BG, OK_BORDER
        elif down:
            brd, bgc = ERR_BORDER, ERR_BG
            badge, bfg, bbg, bbrd = st["s6_offline"], SALMON_LIGHT, ERR_BG, ERR_BORDER
        else:
            brd, bgc = BORDER_SUBTLE, BG_CARD
            badge, bfg, bbg, bbrd = "ONLINE", BLUE_LIGHT, BG_CALLOUT, BORDER_INFO

        d.rounded_rectangle([x, cy, x + cw, cy + ch], radius=12, fill=bgc, outline=brd, width=2)
        d.text((x + 20, cy + 16), r["name"], font=assets.sans_h2, fill=TEXT_MAIN if is_eve else TEXT_SEC)
        draw_pill(d, x + 20, cy + 70, badge, assets.sans_badge, bfg, bbg, bbrd, 12, 7)

    # Broadcast banner
    if lt >= 0.28:
        by = 398
        d.rounded_rectangle([88, by, W - 88, by + 68], radius=12, fill=BG_CALLOUT, outline=BLUE_ACCENT, width=2)
        d.text(
            (116, by + 21),
            f"Eve OP_CTV Exit Tx (#{rescue['exit_height']}): {rescue['exit_txid']}",
            font=assets.mono_lg,
            fill=MINT,
        )

    # Bottom 5-wallet live balance ledger table
    tx0, ty0, tw, th = 88, 492, W - 176, 488
    d.rounded_rectangle([tx0, ty0, tx0 + tw, ty0 + th], radius=14, fill=BG_CARD, outline=BORDER_SUBTLE, width=2)
    d.text((tx0 + 26, ty0 + 18), st["s6_tbl_h"], font=assets.sans_h2, fill=TEXT_MAIN)

    hy = ty0 + 68
    d.rectangle([tx0 + 2, hy, tx0 + tw - 2, hy + 46], fill=BG_SUBCARD)
    d.text((tx0 + 32, hy + 12), st["s6_col_node"], font=assets.sans_badge, fill=TEXT_MUTED)
    d.text((tx0 + 240, hy + 12), st["s6_col_addr"], font=assets.sans_badge, fill=TEXT_MUTED)
    d.text((tx0 + 1060, hy + 12), st["s6_col_share"], font=assets.sans_badge, fill=TEXT_MUTED)
    d.text((tx0 + 1320, hy + 12), st["s6_col_rec"], font=assets.sans_badge, fill=TEXT_MUTED)

    ry = hy + 56
    for i, r in enumerate(refunds):
        if lt >= 0.42 + i * 0.09:
            d.line([(tx0 + 26, ry + 64), (tx0 + tw - 26, ry + 64)], fill=(30, 45, 74), width=1)
            draw_check_icon(d, tx0 + 46, ry + 32, 13, MINT)
            d.text((tx0 + 76, ry + 18), r["name"], font=assets.sans_h3, fill=TEXT_MAIN)
            d.text((tx0 + 240, ry + 20), r["payout_address"], font=assets.mono_md, fill=BLUE_LIGHT)
            d.text((tx0 + 1060, ry + 20), f"{r['share_pct']:.1f}%", font=assets.mono_md, fill=TEXT_SEC)
            d.text((tx0 + 1320, ry + 18), f"{r['received_krista']:.8f} KRISTA", font=assets.mono_lg, fill=MINT)
        ry += 72

    return img


def render_scene_7(bg: Image.Image, assets: Assets, st: Dict[str, Any], tx: Dict[str, Any], lt: float) -> Image.Image:
    img = bg.copy()
    d = ImageDraw.Draw(img)

    ly = 148
    img.paste(assets.logo_lg, ((W - assets.logo_lg.width) // 2, ly), assets.logo_lg)

    title_font = fit_title_font(d, st["s7_title"], FONT_SANS_BOLD, 38, W - 180)
    tw, _ = text_size(d, st["s7_title"], title_font)
    d.text(((W - tw) // 2, ly + assets.logo_lg.height + 34), st["s7_title"], font=title_font, fill=TEXT_MAIN)

    sub_lines = wrap_text(d, st["s7_sub"], assets.sans_body, 1400)
    sy = ly + assets.logo_lg.height + 98
    for line in sub_lines:
        lw, _ = text_size(d, line, assets.sans_body)
        d.text(((W - lw) // 2, sy), line, font=assets.sans_body, fill=TEXT_SEC)
        sy += 34

    # Feature pills centered
    if lt >= 0.20:
        pill_widths = [text_size(d, p, assets.sans_h3)[0] + 44 for p in st["s7_pills"]]
        total_pw = sum(pill_widths) + 28 * (len(pill_widths) - 1)
        px = (W - total_pw) // 2
        py = sy + 44
        for ptxt in st["s7_pills"]:
            w_p = draw_pill(d, px, py, ptxt, assets.sans_h3, BLUE_LIGHT, BG_CALLOUT, BORDER_INFO, 22, 12)
            px += w_p + 28

    # Reproduce CTA card
    if lt >= 0.42:
        bx, by, bw, bh = 180, 620, W - 360, 260
        d.rounded_rectangle([bx, by, bx + bw, by + bh], radius=16, fill=BG_CARD, outline=OK_BORDER, width=2)
        d.text((bx + 36, by + 28), st["s7_cta_h"], font=assets.sans_h2, fill=MINT)
        d.rounded_rectangle([bx + 36, by + 84, bx + bw - 36, by + 154], radius=10, fill=(9, 14, 27), outline=BORDER_INFO, width=1)
        d.text((bx + 58, by + 106), "python3 contrib/demos/trustless_shared_mn_demo.py", font=assets.mono_lg, fill=TEXT_MAIN)
        d.text((bx + 36, by + 184), st["s7_cta_sub"], font=assets.mono_sm, fill=BLUE_LIGHT)
        d.text((bx + 36, by + 216), st["s7_docs"], font=assets.sans_small, fill=TEXT_MUTED)

    return img


SCENE_BUILDERS: List[Tuple[float, Callable[..., Image.Image]]] = [
    (9.0, render_scene_1),
    (10.0, render_scene_2),
    (11.0, render_scene_3),
    (9.0, render_scene_4),
    (10.0, render_scene_5),
    (11.0, render_scene_6),
    (8.0, render_scene_7),
]


def _h264_encoder_args() -> List[str]:
    """Select an available H.264 encoder for portable browser/social MP4 output."""
    proc = subprocess.run(
        ["ffmpeg", "-hide_banner", "-encoders"],
        capture_output=True, text=True, check=False,
    )
    tokens = set(proc.stdout.split()) if proc.returncode == 0 else set()
    if "libx264" in tokens:
        return ["-c:v", "libx264", "-preset", "fast", "-crf", "20"]
    if "libopenh264" in tokens:
        return ["-c:v", "libopenh264", "-profile", "high", "-coder", "cabac", "-b:v", "4M"]
    return ["-c:v", "mpeg4", "-q:v", "4"]


def render_video(
    transcript: Dict[str, Any],
    lang: str,
    mp4_path: Path,
    gif_path: Optional[Path] = None,
    keyframes_dir: Optional[Path] = None,
    no_audio: bool = False,
    voice: Optional[str] = None,
    no_music: bool = False,
) -> None:
    assets = Assets()
    st = strings_for(lang, transcript)
    bg = make_grid_canvas()

    mp4_path.parent.mkdir(parents=True, exist_ok=True)
    if keyframes_dir is not None:
        keyframes_dir.mkdir(parents=True, exist_ok=True)

    min_durs = [d for d, _ in SCENE_BUILDERS]
    audio_tmp_obj: Optional[tempfile.TemporaryDirectory[str]] = None
    wav_path: Optional[Path] = None
    if not no_audio:
        print(f"Synthesizing {lang.upper()} narration + audio mix...", flush=True)
        audio_tmp_obj = tempfile.TemporaryDirectory()
        scene_durs, wav_path = build_demo_audio_track(
            lang=lang,
            min_scene_durs=min_durs,
            wav_path=Path(audio_tmp_obj.name) / "narration_mix.wav",
            voice=voice,
            include_music=not no_music,
        )
    else:
        scene_durs = min_durs

    scene_frames: List[Tuple[int, int, Callable[..., Image.Image]]] = []
    total_frames = 0
    for idx, (dur_s, (_, fn)) in enumerate(zip(scene_durs, SCENE_BUILDERS)):
        nf = max(1, int(round(dur_s * FPS)))
        scene_frames.append((idx, nf, fn))
        total_frames += nf

    audio_in_args: List[str] = ["-i", str(wav_path)] if wav_path is not None else []
    mux_args: List[str] = (
        ["-map", "0:v:0", "-map", "1:a:0", *_h264_encoder_args(), "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-ac", "2", "-shortest"]
        if wav_path is not None
        else [*_h264_encoder_args(), "-pix_fmt", "yuv420p"]
    )
    cmd = [
        "ffmpeg", "-y",
        "-loglevel", "error",
        "-f", "rawvideo",
        "-vcodec", "rawvideo",
        "-pix_fmt", "rgb24",
        "-s", f"{W}x{H}",
        "-r", str(FPS),
        "-i", "-",
        *audio_in_args,
        *mux_args,
        "-movflags", "+faststart",
        str(mp4_path),
    ]

    rendered_end_frames: Dict[int, Image.Image] = {}
    global_frame = 0

    with tempfile.TemporaryFile(mode="w+b") as ff_err:
        ff = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=ff_err)
        assert ff.stdin is not None
        try:
            try:
                for idx, nf, fn in scene_frames:
                    # Capture one crisp keyframe at ~88% of each scene
                    kf_target = max(0, int(round(nf * 0.88)))
                    prev_last = rendered_end_frames.get(idx - 1)
                    cached_bucket: Optional[float] = None
                    cached_body: Optional[Image.Image] = None
                    for f in range(nf):
                        lt = f / max(1, nf - 1)
                        bucket = round(lt * 50) / 50.0
                        if cached_body is None or bucket != cached_bucket:
                            cached_bucket = bucket
                            cached_body = fn(bg, assets, st, transcript, bucket)
                        cur = cached_body.copy()
                        gprog = (global_frame + 1) / max(1, total_frames)
                        draw_chrome(cur, assets, st, idx, gprog)

                        if prev_last is not None and f < CROSSFADE_FRAMES:
                            alpha = (f + 1) / float(CROSSFADE_FRAMES + 1)
                            out_frame = Image.blend(prev_last, cur, alpha)
                        else:
                            out_frame = cur

                        if f == nf - 1:
                            rendered_end_frames[idx] = cur
                        if keyframes_dir is not None and f == kf_target:
                            cur.save(keyframes_dir / f"scene_{idx+1}.png")

                        ff.stdin.write(out_frame.tobytes())
                        global_frame += 1
            except BrokenPipeError:
                pass
            finally:
                try:
                    ff.stdin.close()
                except BrokenPipeError:
                    pass

            ret = ff.wait(timeout=180)
            if ret != 0:
                ff_err.seek(0)
                stderr = ff_err.read().decode("utf-8", errors="replace")
                raise RuntimeError(f"ffmpeg MP4 encode failed ({ret}):\n{stderr}")
        finally:
            if ff.poll() is None:
                ff.kill()
                ff.wait()
            if audio_tmp_obj is not None:
                audio_tmp_obj.cleanup()

    dur_total_s = total_frames / float(FPS)
    audio_label = "AAC 48kHz stereo" if wav_path is not None else "silent"
    print(f"Rendered {mp4_path} ({total_frames} frames / {dur_total_s:.2f}s @ {FPS}fps, {audio_label})", flush=True)

    if gif_path is not None:
        gif_path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory() as gtmp:
            palette = Path(gtmp) / "palette.png"
            vf_common = "fps=10,scale=960:-1:flags=lanczos"
            subprocess.run(
                ["ffmpeg", "-y", "-loglevel", "error", "-i", str(mp4_path), "-vf", f"{vf_common},palettegen=stats_mode=diff", str(palette)],
                capture_output=True, text=True, check=True,
            )
            subprocess.run(
                ["ffmpeg", "-y", "-loglevel", "error", "-i", str(mp4_path), "-i", str(palette),
                 "-lavfi", f"{vf_common} [x]; [x][1:v] paletteuse=dither=bayer:bayer_scale=5", str(gif_path)],
                capture_output=True, text=True, check=True,
            )
        print(f"Rendered {gif_path}", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Render KTIP-0013 showcase video and GIF.")
    parser.add_argument("--transcript", type=Path, required=True, help="Live JSON transcript from trustless_shared_mn_demo.py")
    parser.add_argument("--lang", choices=["en", "tr"], default="en", help="Language for titles and captions")
    parser.add_argument("--mp4", type=Path, required=True, help="Output MP4 path")
    parser.add_argument("--gif", type=Path, default=None, help="Optional output GIF preview path")
    parser.add_argument("--keyframes-dir", type=Path, default=None, help="Optional directory to dump one PNG per scene")
    parser.add_argument("--no-audio", action="store_true", help="Disable voiceover narration and audio mix")
    parser.add_argument("--voice", type=str, default=None, help="Optional neural TTS voice override")
    parser.add_argument("--no-music", action="store_true", help="Omit ambient pad bed (narration and cues only)")
    args = parser.parse_args()

    transcript = json.loads(args.transcript.read_text(encoding="utf-8"))
    render_video(
        transcript,
        args.lang,
        args.mp4,
        args.gif,
        args.keyframes_dir,
        no_audio=args.no_audio,
        voice=args.voice,
        no_music=args.no_music,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
