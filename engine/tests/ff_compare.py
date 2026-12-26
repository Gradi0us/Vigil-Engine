"""So các dải điểm ảnh do guest D3D8 và D3D9 ghi ra."""
import sys


def frames(path):
    seen = 0
    peak = None
    with open(path, encoding="utf-8", errors="replace") as stream:
        for line in stream:
            if line.startswith("FFMAX "):
                peak = line.strip()
            if not line.startswith("FF "):
                continue
            _, frame, *runs = line.split()
            if int(frame) != seen:
                raise ValueError(f"{path} thiếu khung {seen}")
            pixels = bytearray()
            for run in runs:
                length, rgba = run.split(":")
                if not 0 < int(length) <= 4096 or len(rgba) != 8:
                    raise ValueError(run)
                pixels.extend(bytes.fromhex(rgba) * int(length))
            if len(pixels) != 64 * 64 * 4:
                raise ValueError(f"{path} sai kích thước khung {seen}")
            seen += 1
            yield pixels
    if seen != 232 or not peak or not peak.startswith("FFMAX 200 "):
        raise ValueError(f"{path} thiếu ảnh hoặc số đo")
    print(path, peak)


def compare(a, b):
    left, right = frames(a), frames(b)
    for frame in range(232):
        x, y = next(left), next(right)
        if x == y:
            continue
        for i, (u, v) in enumerate(zip(x, y)):
            if abs(u - v) > 1:
                raise SystemExit(f"SAI khung {frame} ({i//4%64},{i//256}) "
                                 f"kênh {'ARGB'[i%4]} {u} và {v}")
    for seq in (left, right):
        if next(seq, None) is not None:
            raise ValueError("Thừa ảnh")


if __name__ == "__main__":
    compare(*sys.argv[1:])
