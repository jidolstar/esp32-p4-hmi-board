"""Embed the sample-suite WAV as 16 kHz mono PCM for both hosts."""

import argparse
import struct
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "samples/suite/assets/sounds/volume_preview.wav"
OUTPUT = ROOT / "modules/settings/include/hmi/settings/volume_preview.inc"
TARGET_RATE = 16000


def generate(source: Path = SOURCE) -> str:
    with wave.open(str(source), "rb") as wav:
        channels = wav.getnchannels()
        if channels not in (1, 2) or wav.getsampwidth() != 2 or wav.getcomptype() != "NONE":
            raise ValueError("Expected mono or stereo PCM16 WAV")
        source_rate = wav.getframerate()
        source_frames = wav.getnframes()
        samples = list(struct.iter_unpack("<" + "h" * channels, wav.readframes(source_frames)))
    if source_rate < TARGET_RATE or len(samples) != source_frames or not samples:
        raise ValueError("Invalid preview sample rate or frame count")

    output = []
    # Average the samples over each output interval before reducing the rate.
    for index in range(source_frames * TARGET_RATE // source_rate):
        start = index * source_rate
        end = start + source_rate
        total = 0
        for frame in range(start // TARGET_RATE, (end - 1) // TARGET_RATE + 1):
            overlap = min(end, (frame + 1) * TARGET_RATE) - max(start, frame * TARGET_RATE)
            total += sum(samples[frame]) * overlap
        output.append(str(round(total / (channels * source_rate))))

    lines = [f"// Generated from assets/sounds/{source.name} by tools/assets/audio/generate_preview.py."]
    lines.extend("    " + ", ".join(output[index:index + 16]) + "," for index in range(0, len(output), 16))
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify the checked-in PCM data")
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    generated = generate(args.source)
    if args.check:
        if not args.output.exists() or args.output.read_text(encoding="utf-8") != generated:
            parser.exit(1, "Preview PCM needs regeneration.\n")
    else:
        args.output.write_text(generated, encoding="utf-8", newline="\n")
    print(f"Preview PCM {'verified' if args.check else 'generated'} at {TARGET_RATE} Hz mono")


if __name__ == "__main__":
    main()
