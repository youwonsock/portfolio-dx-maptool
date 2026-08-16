"""Assemble portfolio GIFs from Computer Use screenshots.

This script never launches or captures MapTool.  It only resizes and encodes
the manually captured GUI frames under Docs/Images/Portfolio/HQ/frames.
"""

from __future__ import annotations

from pathlib import Path

from PIL import Image


REPO_ROOT = Path(__file__).resolve().parents[1]
FRAME_ROOT = REPO_ROOT / "Docs" / "Images" / "Portfolio" / "HQ" / "frames"
OUTPUT_ROOT = FRAME_ROOT.parent
MAX_WIDTH = 1000

FEATURE_DURATIONS_MS = {
    "quadtree": 900,
    "frustum-culling": 800,
    "heightmap": 750,
    "texture-splatting": 750,
    "lod": 1000,
    "animation": 140,
    "gpu-instancing": 220,
    "normal-mapping": 950,
    "environment-mapping": 950,
    "depth-map-shadow": 950,
    "save-load": 1000,
}


def resize(frame: Image.Image) -> Image.Image:
    frame = frame.convert("RGB")
    if frame.width <= MAX_WIDTH:
        return frame
    height = round(frame.height * MAX_WIDTH / frame.width)
    return frame.resize((MAX_WIDTH, height), Image.Resampling.LANCZOS)


def build_gif(feature: str, duration_ms: int) -> Path:
    frame_dir = FRAME_ROOT / feature
    paths = sorted(frame_dir.glob("*.jpg")) + sorted(frame_dir.glob("*.png"))
    if not paths:
        raise RuntimeError(f"No manually captured frames found for {feature}")

    resized = []
    for path in paths:
        with Image.open(path) as source:
            resized.append(resize(source))

    palette = resized[0].quantize(colors=128, method=Image.Quantize.MEDIANCUT)
    encoded = [
        frame.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG)
        for frame in resized
    ]

    output = OUTPUT_ROOT / f"{feature}.gif"
    output.parent.mkdir(parents=True, exist_ok=True)
    encoded[0].save(
        output,
        save_all=True,
        append_images=encoded[1:],
        duration=duration_ms,
        loop=0,
        optimize=True,
        disposal=2,
    )
    return output


def main() -> None:
    for feature, duration_ms in FEATURE_DURATIONS_MS.items():
        output = build_gif(feature, duration_ms)
        print(f"{output.relative_to(REPO_ROOT)} ({output.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
