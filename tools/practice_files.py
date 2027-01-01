#!/usr/bin/env python3
"""Makes the practice files for the lessons that can't be drawn by the program: a layered picture and sounds.

    pip install cairosvg pillow numpy piper-tts      (and ffmpeg)
    python3 tools/practice_files.py [piper voice .onnx]

The heads for the turnaround are drawn by the program itself (core/StarterViews.cpp):

    ASP_ONLY=turning ASP_HEADS=/tmp/heads build/aspcheck && python3 tools/practice_files.py --heads /tmp/heads

The voice is en_US-ljspeech-medium of the piper voices (made from recordings in the public domain). Without it, only the
other files are made."""
import io, re, struct, subprocess, sys, tempfile, wave
from pathlib import Path

import numpy as np
from PIL import Image

LESSONS = Path(__file__).resolve().parent.parent / "resources/lessons"


def group(svg, name):
    """One <g id> of a picture, alone."""
    import cairosvg
    parts = re.split(r'(?=<g id=)', svg)
    head, groups = parts[0], parts[1:]
    return Image.open(io.BytesIO(cairosvg.svg2png(bytestring=(head + next(g for g in groups if f'id="{name}"' in g).replace("</svg>", "") + "</svg>").encode()))).convert("RGBA")


def packed(row):
    out, i, row = bytearray(), 0, bytes(row)
    while i < len(row):
        n = 1
        while i + n < len(row) and n < 128 and row[i + n] == row[i]:
            n += 1
        if n > 2:
            out += bytes([257 - n, row[i]])
        else:
            n = 1
            while i + n < len(row) and n < 128 and not (i + n + 2 < len(row) and row[i + n] == row[i + n + 1] == row[i + n + 2]):
                n += 1
            out += bytes([n - 1]) + row[i:i + n]
        i += n
    return bytes(out)


def plane(a):
    rows = [packed(r) for r in a]
    return b"".join(struct.pack(">H", len(r)) for r in rows) + b"".join(rows)


def psd(size, layers):
    """layers, bottom to top: (name, picture or None, kind): kind 0 = a picture (4 = one that is hidden), 1 = head of a group, 3 = its end"""
    records, data = b"", b""
    for name, pic, kind in layers:
        box = pic.getbbox() if pic else (0, 0, 0, 0)
        a = np.array(pic.crop(box)) if pic else None
        records += struct.pack(">4iH", box[1], box[0], box[3], box[2], 4)
        for channel, index in ((-1, 3), (0, 0), (1, 1), (2, 2)):
            c = struct.pack(">H", 1) + plane(a[:, :, index]) if pic else struct.pack(">H", 0)
            records += struct.pack(">hI", channel, len(c))
            data += c
        pascal = bytes([len(name)]) + name.encode()
        pascal += bytes(-len(pascal) % 4)
        wide = struct.pack(">I", len(name)) + name.encode("utf-16-be")
        wide += bytes(-len(wide) % 4)
        more = b"8BIMluni" + struct.pack(">I", len(wide)) + wide
        if kind in (1, 3):
            more += b"8BIMlsct" + struct.pack(">II", 12, kind) + b"8BIM" + (b"pass" if kind == 1 else b"norm")
        extra = struct.pack(">II", 0, 0) + pascal + more
        records += b"8BIM" + (b"pass" if kind == 1 else b"norm") + bytes([255, 0, 2 if kind == 4 else 0, 0]) + struct.pack(">I", len(extra)) + extra
    info = struct.pack(">h", len(layers)) + records + data
    info += bytes(-len(info) % 4)
    whole = Image.new("RGBA", size, "white")
    for _, pic, kind in layers:
        if pic and kind != 4:
            whole.alpha_composite(pic)
    flat = np.array(whole)
    rows = [[packed(r) for r in flat[:, :, c]] for c in range(3)]
    return (b"8BPS" + struct.pack(">H6xHIIHH", 1, 3, size[1], size[0], 8, 3) + struct.pack(">II", 0, 0)
            + struct.pack(">I", len(info) + 8) + struct.pack(">I", len(info)) + info + struct.pack(">I", 0)
            + struct.pack(">H", 1) + b"".join(struct.pack(">H", len(r)) for c in rows for r in c) + b"".join(r for c in rows for r in c))


def sound(name, samples, rate=44100):
    with tempfile.NamedTemporaryFile(suffix=".wav") as f:
        with wave.open(f.name, "wb") as w:
            w.setparams((1, 2, rate, 0, "NONE", ""))
            w.writeframes((np.clip(samples, -1, 1) * 32000).astype("<i2").tobytes())
        mp3(name, f.name)


def mp3(name, wav):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", wav, "-map_metadata", "-1", "-fflags", "+bitexact", "-b:a", "96k", str(LESSONS / "files/sounds" / name)], check=True)


def tune():
    rate, beat = 44100, 0.3
    out = np.zeros(int(rate * beat * 32) + rate)
    def note(at, midi, lasts, loud):
        t = np.arange(int(rate * lasts)) / rate
        f = 440 * 2 ** ((midi - 69) / 12)
        s = (np.sin(2 * np.pi * f * t) + 0.35 * np.sin(4 * np.pi * f * t) + 0.12 * np.sin(6 * np.pi * f * t)) * np.exp(-t * 5 / lasts) * np.minimum(1, t * 200)
        i = int(at * beat * rate)
        out[i:i + len(s)] += s * loud
    for i, m in enumerate([72, 76, 79, 76, 74, 77, 81, 77, 76, 79, 84, 79, 77, 74, 71, 74, 72, 76, 79, 76, 81, 77, 74, 77, 79, 76, 74, 71, 72, 79, 72]):
        note(i, m, 0.5, 0.28)
    for i, m in enumerate([48, 50, 52, 43, 48, 53, 43, 48]):
        note(i * 4, m, 1.1, 0.4)
        note(i * 4 + 2, m + 7, 0.8, 0.25)
    return out[:int(rate * beat * 32)]


def boing():
    t = np.arange(int(44100 * 0.9)) / 44100
    f = 170 + 90 * np.exp(-t * 3) * np.sin(2 * np.pi * 11 * t) + 60 * t
    return np.sin(2 * np.pi * np.cumsum(f) / 44100) * np.exp(-t * 4.5) * np.minimum(1, t * 300) * 0.8


if sys.argv[1:2] == ["--heads"]:
    (LESSONS / "files/turnaround").mkdir(parents=True, exist_ok=True)
    for name in ("Halfway", "Side"):
        front_first = sorted((Path(sys.argv[2]) / name.lower()).glob("*.png"))
        layers = [(f.stem.split(" ", 1)[1], Image.open(f).convert("RGBA"), 0) for f in reversed(front_first)]
        (LESSONS / "files/turnaround" / f"{name}.psd").write_bytes(psd(layers[0][1].size, layers))
    sys.exit()

svg = (LESSONS / "art/robot.svg").read_text()
g = lambda name: group(svg, name)
(LESSONS / "files/layers/Robot.psd").write_bytes(psd((700, 640), [
    ("Legs", g("Legs"), 0), ("Left arm", g("Left arm"), 0), ("Body", g("Body"), 0), ("Head", g("Head"), 0),
    ("</Layer group>", None, 3), ("Closed", g("Eyes closed"), 4), ("Open", g("Eyes open"), 0), ("Eyes", None, 1),
    ("Arm", g("Arm"), 0), ("Hand", g("Hand"), 0)]))
sound("Music.mp3", tune())
sound("Boing.mp3", boing())
if len(sys.argv) > 1:
    with tempfile.NamedTemporaryFile(suffix=".wav") as f:
        subprocess.run([sys.executable, "-m", "piper", "-m", sys.argv[1], "-f", f.name], input=b"Hello! I am so happy to see you.", check=True)
        mp3("Voice.mp3", f.name)
