#!/usr/bin/env python3
"""Neural TTS narration, ambient bed, and UI sound design for KTIP-0013 demos."""

from __future__ import annotations

import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
import soundfile as sf
from scipy import signal

SAMPLE_RATE = 48000
VOICE_CACHE_DIR = Path.home() / ".cache" / "piper-voices"

DEFAULT_VOICES: Dict[str, str] = {
    "en": "en_US-ryan-high",
    "tr": "tr_TR-dfki-medium",
}

DEFAULT_LENGTH_SCALES: Dict[str, float] = {
    "en": 0.96,
    "tr": 0.95,
}
DEFAULT_SENTENCE_SILENCE = 0.22

VOICE_URLS: Dict[str, Dict[str, str]] = {
    "en_US-ryan-high": {
        "model": "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/ryan/high/en_US-ryan-high.onnx",
        "config": "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/ryan/high/en_US-ryan-high.onnx.json",
    },
    "en_US-lessac-high": {
        "model": "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/high/en_US-lessac-high.onnx",
        "config": "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/high/en_US-lessac-high.onnx.json",
    },
    "tr_TR-dfki-medium": {
        "model": "https://huggingface.co/rhasspy/piper-voices/resolve/main/tr/tr_TR/dfki/medium/tr_TR-dfki-medium.onnx",
        "config": "https://huggingface.co/rhasspy/piper-voices/resolve/main/tr/tr_TR/dfki/medium/tr_TR-dfki-medium.onnx.json",
    },
}

NARRATION_SCRIPTS: Dict[str, List[str]] = {
    "en": [
        "Meet KristaTech K-T-I-P thirteen. Five strangers can now co-fund a single 4,200 Krista Masternode with zero custody risk. Unlike legacy shared pools where an operator or majority can steal funds, KristaTech enforces trustlessness right inside Bitcoin-grade consensus.",
        "First, all five independent wallets generate their own keys locally. No private key ever leaves a node. Every daemon independently derives and verifies the exact same Taproot vault: a five-of-five MuSig 2 key-path, a unilateral op C-T-V plus C-S-V refund leaf, and an unspendable admin leaf.",
        "Next, all five wallets co-fund the vault atomically using a single bip 371 P-S-B-T. Each node signs only its own input slice. Once confirmed on chain, the five partners produce one compact 64-byte MuSig 2 Schnorr signature to lock immutable 20 percent reward splits directly into reward D-B.",
        "What if the V-P-S operator disappears while two co-owners are offline? Alice, Bob, and Carol can still rotate the operator B-L-S key with a three-of-five signature on the K-T Pro-T-X leaf. Because that leaf ends in op false, no majority can ever spend the collateral or touch payout shares.",
        "Let's test two live exploits on our running chain. First, Eve tries to exit early before the relative C-S-V timelock matures, and is rejected immediately as non bip 68 final. Next, she alters a single output by just one satoshi, and is blocked instantly by op check template verify.",
        "Now the ultimate catastrophe test: we shut down Alice, Bob, Carol, and Dave completely. Four of five nodes are gone. Yet Eve alone signs the one-of-five op C-T-V exit, broadcasts it, and consensus automatically returns exact proportional principal to all five wallets.",
        "This is not slideware. It runs live on KristaTech version 2.4 with zero premine and a 210 million hard cap. Verify the entire five-node demo on your own machine in eleven seconds.",
    ],
    "tr": [
        "KristaTech K-T-İ-P 13 ile tanışın. Birbirine güvenmeyen beş bağımsız kullanıcı, artık sıfır emanet riskiyle tek bir 4 bin 200 Krista Masternode kurabiliyor. Klasik havuzların aksine, emanetsizlik doğrudan konsensüs katmanında garanti altına alınıyor.",
        "İlk adımda beş bağımsız cüzdan kendi anahtarını yerel olarak üretir; hiçbir gizli anahtar düğümden dışarı çıkmaz. Beş düğümün tamamı birebir aynı Taproot kasasını bağımsız doğrular: beşte beş MuSig 2 ana yolu, tek taraflı O-P C-T-V iade yaprağı ve harcanamaz yönetim yaprağı.",
        "Ardından beş cüzdan, tek bir atomik B-İ-P 371 P-S-B-T işlemiyle kasayı ortaklaşa fonlar. Her düğüm yalnızca kendi girdisini yerel imzalar. Onay sonrası beşte beş MuSig 2 Schnorr imzasıyla değişmez yüzde 20 ödül payları doğrudan reward D-B defterine kazınır.",
        "Peki iki ortak çevrimdışıyken V-P-S operatörünü değiştirmek gerekirse? Alice, Bob ve Carol, K-T ProTX yaprağında üçte beş imzayla operatör B-L-S anahtarını yenileyebilir. Bu yaprak O-P FALSE ile bittiği için hiçbir çoğunluk anaparaya dokunamaz veya ödül paylarını değiştiremez.",
        "Şimdi canlı zincirde iki gerçek saldırıyı test edelim. Önce Eve, göreli C-S-V zaman kilidi dolmadan erken çıkış dener ve B-İ-P 68 kuralı ile anında reddedilir. Ardından geçerli çıkış işleminden sadece tek bir satoshi eksiltir; O-P C-T-V şablon doğrulaması bu müdahaleyi anında engeller.",
        "Sırada felaket senaryosu var: Alice, Bob, Carol ve Dave süreçlerini tamamen durduruyoruz. Beş düğümden dördü çevrimdışı. Buna rağmen hayatta kalan tek ortak Eve, beşte bir O-P C-T-V çıkışını yayınlar ve beş cüzdanın tamamı anaparasını eksiksiz geri alır.",
        "Bu yalnızca kağıt üzerinde bir vaat değil; sıfır premine ve 210 milyon sabit arzlı KristaTech sürüm 2 nokta 4 üzerinde canlı çalışıyor. Tüm beş düğümlü demoyu kendi makinenizde 11 saniyede doğrulayabilirsiniz.",
    ],
}

_PIPER_WORKER = r"""
import json, sys, wave
from pathlib import Path
from piper_tts import PiperVoice, SynthesisConfig

spec = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
voice = PiperVoice.load(spec["model"], spec["config"])
cfg = SynthesisConfig(
    length_scale=spec["length_scale"],
    sentence_silence=spec["sentence_silence"],
)
for item in spec["jobs"]:
    with wave.open(item["out"], "wb") as wf:
        voice.synthesize_wav(item["text"], wf, syn_config=cfg)
"""


def _find_uvx() -> str:
    found = shutil.which("uvx")
    if found:
        return found
    fallback = Path.home() / ".local" / "bin" / "uvx"
    if fallback.is_file():
        return str(fallback)
    raise RuntimeError("Neither piper_tts module nor uvx binary was found for TTS synthesis.")


def _download_atomic(url: str, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_suffix(dest.suffix + f".{os.getpid()}.part")
    try:
        subprocess.run(
            ["curl", "-fsSL", "--http1.1", "--retry", "3", "-o", str(part), url],
            check=True,
            timeout=300,
        )
        if not part.is_file() or part.stat().st_size == 0:
            raise RuntimeError(f"Downloaded empty file from {url}")
        part.replace(dest)
    finally:
        if part.exists():
            part.unlink(missing_ok=True)


def _ensure_voice_files(voice_name_or_path: str) -> Tuple[Path, Path]:
    cand = Path(voice_name_or_path).expanduser()
    if cand.is_file():
        cfg = Path(str(cand) + ".json")
        if not cfg.is_file():
            raise FileNotFoundError(f"Missing Piper voice config sidecar: {cfg}")
        return cand, cfg

    if voice_name_or_path not in VOICE_URLS:
        known = ", ".join(sorted(VOICE_URLS.keys()))
        raise ValueError(f"Unknown Piper voice '{voice_name_or_path}' (known: {known}, or pass path to .onnx)")

    urls = VOICE_URLS[voice_name_or_path]
    model_path = VOICE_CACHE_DIR / f"{voice_name_or_path}.onnx"
    cfg_path = VOICE_CACHE_DIR / f"{voice_name_or_path}.onnx.json"
    if not model_path.is_file() or model_path.stat().st_size == 0:
        _download_atomic(urls["model"], model_path)
    if not cfg_path.is_file() or cfg_path.stat().st_size == 0:
        _download_atomic(urls["config"], cfg_path)
    return model_path, cfg_path


def synthesize_tts_clips(
    lang: str,
    out_dir: Path,
    voice: Optional[str] = None,
    length_scale: Optional[float] = None,
) -> List[Path]:
    """Synthesize per-scene WAV voiceover clips via local Piper neural TTS."""
    if lang not in NARRATION_SCRIPTS:
        raise ValueError(f"Unsupported narration language: {lang}")

    chosen_voice = voice or DEFAULT_VOICES[lang]
    model_path, cfg_path = _ensure_voice_files(chosen_voice)
    scale = length_scale if length_scale is not None else DEFAULT_LENGTH_SCALES[lang]
    scripts = NARRATION_SCRIPTS[lang]
    out_dir.mkdir(parents=True, exist_ok=True)

    jobs: List[Dict[str, str]] = []
    out_paths: List[Path] = []
    for idx, text in enumerate(scripts):
        clip_path = out_dir / f"scene_{idx + 1}.wav"
        jobs.append({"text": text, "out": str(clip_path)})
        out_paths.append(clip_path)

    spec_path = out_dir / "tts_spec.json"
    spec_path.write_text(
        json.dumps(
            {
                "model": str(model_path),
                "config": str(cfg_path),
                "length_scale": float(scale),
                "sentence_silence": float(DEFAULT_SENTENCE_SILENCE),
                "jobs": jobs,
            },
            ensure_ascii=False,
            indent=2,
        ),
        encoding="utf-8",
    )

    try:
        __import__("piper_tts")
        cmd = [sys.executable, "-c", _PIPER_WORKER, str(spec_path)]
    except ImportError:
        uvx = _find_uvx()
        cmd = [uvx, "--from", "piper-tts", "python", "-c", _PIPER_WORKER, str(spec_path)]

    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Piper TTS synthesis failed (exit {proc.returncode}):\n{proc.stdout}\n{proc.stderr}"
        )

    for p in out_paths:
        if not p.is_file() or p.stat().st_size == 0:
            raise RuntimeError(f"TTS clip missing or empty: {p}")
    return out_paths


def _decode_and_clean_speech(audio_path: Path, sample_rate: int = SAMPLE_RATE) -> np.ndarray:
    """Decode TTS audio to mono float32, trim edge silence, and apply 80Hz high-pass cleanup."""
    proc = subprocess.run(
        [
            "ffmpeg", "-v", "error", "-i", str(audio_path),
            "-f", "f32le", "-ac", "1", "-ar", str(sample_rate), "pipe:1",
        ],
        capture_output=True,
        check=True,
    )
    audio = np.frombuffer(proc.stdout, dtype=np.float32).copy()
    if audio.size == 0:
        raise RuntimeError(f"Decoded empty audio buffer from {mp3_path}")

    nz = np.flatnonzero(np.abs(audio) >= 1e-4)
    if nz.size > 0:
        pad = int(0.04 * sample_rate)
        start = max(0, int(nz[0]) - pad)
        end = min(audio.size, int(nz[-1]) + 1 + pad)
        audio = audio[start:end]

    if audio.size > 24:
        sos = signal.butter(2, 80.0, btype="highpass", fs=sample_rate, output="sos")
        audio = signal.sosfiltfilt(sos, audio).astype(np.float32)

    return audio


def _synthesize_ambient_bed(total_samples: int, sample_rate: int = SAMPLE_RATE) -> np.ndarray:
    """Create a warm, unobtrusive D-minor9 dark-tech stereo pad scaled near -27 dBFS."""
    t = np.arange(total_samples, dtype=np.float64) / float(sample_rate)
    # D2, A2, E3, A3, F#3 intervals
    freqs = [73.42, 110.0, 164.81, 220.0, 185.00]
    weights = [0.34, 0.28, 0.16, 0.12, 0.10]

    left = np.zeros(total_samples, dtype=np.float64)
    right = np.zeros(total_samples, dtype=np.float64)
    for i, (f0, w) in enumerate(zip(freqs, weights)):
        p1 = i * 0.85
        p2 = i * 1.37 + 0.6
        l_osc = np.sin(2.0 * math.pi * (f0 * 0.9965) * t + p1) + 0.25 * np.sin(2.0 * math.pi * (f0 * 2.0) * t + p2)
        r_osc = np.sin(2.0 * math.pi * (f0 * 1.0035) * t + p2) + 0.25 * np.sin(2.0 * math.pi * (f0 * 2.0) * t + p1)
        left += w * l_osc
        right += w * r_osc

    lfo = 0.78 + 0.22 * np.sin(2.0 * math.pi * 0.07 * t)
    bed = np.stack([left * lfo, right * (0.78 + 0.22 * np.cos(2.0 * math.pi * 0.055 * t))], axis=1)

    sos = signal.butter(2, 600.0, btype="lowpass", fs=sample_rate, output="sos")
    bed[:, 0] = signal.sosfiltfilt(sos, bed[:, 0])
    bed[:, 1] = signal.sosfiltfilt(sos, bed[:, 1])

    cur_rms = float(np.sqrt(np.mean(bed ** 2)))
    target_rms = 10.0 ** (-27.0 / 20.0)
    if cur_rms > 1e-8:
        bed *= target_rms / cur_rms
    return bed.astype(np.float32)


def _add_cue(
    buf: np.ndarray,
    t_sec: float,
    tone: np.ndarray,
    gain_l: float,
    gain_r: float,
    sample_rate: int = SAMPLE_RATE,
) -> None:
    start = int(round(t_sec * sample_rate))
    if start < 0 or start >= buf.shape[0]:
        return
    n = min(tone.size, buf.shape[0] - start)
    buf[start : start + n, 0] += (tone[:n] * gain_l).astype(np.float32)
    buf[start : start + n, 1] += (tone[:n] * gain_r).astype(np.float32)


def _make_transition_chime(sample_rate: int = SAMPLE_RATE) -> np.ndarray:
    n = int(0.24 * sample_rate)
    t = np.arange(n, dtype=np.float64) / float(sample_rate)
    env = np.minimum(t / 0.006, 1.0) * np.exp(-t / 0.065)
    sig = env * (0.72 * np.sin(2.0 * math.pi * 880.0 * t) + 0.28 * np.sin(2.0 * math.pi * 1320.0 * t))
    peak = 10.0 ** (-25.0 / 20.0)
    return (sig * (peak / max(np.max(np.abs(sig)), 1e-8))).astype(np.float32)


def _make_block_pulse(sample_rate: int = SAMPLE_RATE) -> np.ndarray:
    n = int(0.20 * sample_rate)
    t = np.arange(n, dtype=np.float64) / float(sample_rate)
    env = np.minimum(t / 0.005, 1.0) * np.exp(-t / 0.055)
    freq = 196.0 - 58.0 * (t / 0.20)
    phase = 2.0 * math.pi * np.cumsum(freq) / float(sample_rate)
    sig = env * (0.70 * np.sin(phase) + 0.30 * np.sin(2.0 * math.pi * 98.0 * t))
    peak = 10.0 ** (-21.0 / 20.0)
    return (sig * (peak / max(np.max(np.abs(sig)), 1e-8))).astype(np.float32)


def _add_rescue_triad(buf: np.ndarray, t_sec: float, sample_rate: int = SAMPLE_RATE) -> None:
    n = int(0.55 * sample_rate)
    t = np.arange(n, dtype=np.float64) / float(sample_rate)
    env = np.minimum(t / 0.008, 1.0) * np.exp(-t / 0.16)
    peak = 10.0 ** (-22.0 / 20.0)
    notes = [(293.66, 0.0, 0.9, 0.7), (369.99, 0.04, 0.75, 0.95), (440.00, 0.08, 0.85, 0.85)]
    for freq, delay, gl, gr in notes:
        sig = (env * np.sin(2.0 * math.pi * freq * t)).astype(np.float32)
        sig *= peak / max(float(np.max(np.abs(sig))), 1e-8)
        _add_cue(buf, t_sec + delay, sig, gl, gr, sample_rate)


def build_demo_audio_track(
    lang: str,
    min_scene_durs: List[float],
    wav_path: Path,
    voice: Optional[str] = None,
    include_music: bool = True,
) -> Tuple[List[float], Path]:
    """Synthesize narration, ducked ambient bed, and UI cues into a stereo 48kHz WAV."""
    if len(min_scene_durs) != len(NARRATION_SCRIPTS[lang]):
        raise ValueError("min_scene_durs length must match the 7 showcase scenes")

    with tempfile.TemporaryDirectory() as tmp:
        mp3_paths = synthesize_tts_clips(lang, Path(tmp), voice=voice)
        speech_clips = [_decode_and_clean_speech(p, SAMPLE_RATE) for p in mp3_paths]

    scene_durs: List[float] = []
    for clip, min_d in zip(speech_clips, min_scene_durs):
        speech_sec = clip.size / float(SAMPLE_RATE)
        # Round up to 0.5s increments so 30fps frame counts are exact integers
        dur = max(float(min_d), math.ceil((speech_sec + 1.45) * 2.0) / 2.0)
        scene_durs.append(dur)

    scene_starts: List[float] = []
    cur_t = 0.0
    for d in scene_durs:
        scene_starts.append(cur_t)
        cur_t += d

    total_samples = int(round(cur_t * SAMPLE_RATE))
    speech_bus = np.zeros(total_samples, dtype=np.float32)

    for start_t, clip in zip(scene_starts, speech_clips):
        offset = int(round((start_t + 0.45) * SAMPLE_RATE))
        n = min(clip.size, max(0, total_samples - offset))
        if n > 0:
            speech_bus[offset : offset + n] += clip[:n]

    active = np.abs(speech_bus) > 1e-3
    if np.any(active):
        cur_rms = float(np.sqrt(np.mean(speech_bus[active] ** 2)))
        target_speech_rms = 10.0 ** (-16.0 / 20.0)
        if cur_rms > 1e-8:
            speech_bus *= target_speech_rms / cur_rms

    mix = np.stack([speech_bus, speech_bus], axis=1).astype(np.float32)

    if include_music:
        bed = _synthesize_ambient_bed(total_samples, SAMPLE_RATE)
        raw_env = np.minimum(np.abs(speech_bus) / 0.045, 1.0).astype(np.float64)
        sos_env = signal.butter(1, 3.0, btype="lowpass", fs=SAMPLE_RATE, output="sos")
        smooth_env = np.clip(signal.sosfiltfilt(sos_env, raw_env), 0.0, 1.0)
        duck_min = 10.0 ** (-5.0 / 20.0)
        duck_gain = (1.0 - (1.0 - duck_min) * smooth_env).astype(np.float32)
        mix += bed * duck_gain[:, None]

    cues = np.zeros((total_samples, 2), dtype=np.float32)
    chime = _make_transition_chime(SAMPLE_RATE)
    for st_t in scene_starts[1:]:
        _add_cue(cues, st_t + 0.02, chime, 0.85, 0.85, SAMPLE_RATE)

    pulse = _make_block_pulse(SAMPLE_RATE)
    _add_cue(cues, scene_starts[4] + 0.14 * scene_durs[4], pulse, 0.90, 0.70, SAMPLE_RATE)
    _add_cue(cues, scene_starts[4] + 0.52 * scene_durs[4], pulse, 0.70, 0.90, SAMPLE_RATE)
    _add_rescue_triad(cues, scene_starts[5] + 0.28 * scene_durs[5], SAMPLE_RATE)
    mix += cues

    # Smooth intro and outro fades
    fi = min(int(0.8 * SAMPLE_RATE), total_samples)
    fo = min(int(2.2 * SAMPLE_RATE), total_samples)
    if fi > 0:
        mix[:fi] *= np.linspace(0.0, 1.0, fi, dtype=np.float32)[:, None]
    if fo > 0:
        mix[-fo:] *= np.linspace(1.0, 0.0, fo, dtype=np.float32)[:, None]

    # Soft ceiling limiter preventing inter-sample clipping into AAC
    mix = (0.92 * np.tanh(mix / 0.92)).astype(np.float32)

    wav_path.parent.mkdir(parents=True, exist_ok=True)
    sf.write(str(wav_path), mix, SAMPLE_RATE, subtype="PCM_16")
    return scene_durs, wav_path
