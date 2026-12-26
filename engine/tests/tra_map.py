"""Ước lượng va chạm trên chuỗi mẫu, không phải chuỗi tra đích thật."""
import bisect
from collections import Counter
import gzip
from pathlib import Path
import re

source = Path(__file__).resolve().parents[2] / "SO-LIEU"
rows = {}
blocks = Counter()
with (source / "perf.map").open() as f:
    for line in f:
        match = re.fullmatch(r"([0-9a-f]+) ([0-9a-f]+) exe_([0-9a-f]+)\s*", line)
        if match:
            addr, size, rip = (int(x, 16) for x in match.groups())
            rows[addr] = size, rip
            blocks[rip] += 1

starts = sorted(rows)
samples = []
with gzip.open(source / "ps.txt.gz", "rt", errors="replace") as f:
    first = False
    for line in f:
        line = line.strip()
        if line == "sample:":
            first = True
        if first and line.startswith("vaddr_in_file:"):
            first = False
            pc = int(line.split()[1], 16)
            i = bisect.bisect_right(starts, pc) - 1
            if i >= 0 and pc - starts[i] < rows[starts[i]][0]:
                samples.append(rows[starts[i]][1])

hits = Counter(samples)
print("rows", sum(blocks.values()), "unique", len(blocks),
      "repeated", sum(n > 1 for n in blocks.values()))
print("samples", len(samples), "sampled_blocks", len(hits))
for shift in (0, 17, 19, 23):
    def slot(x):
        return (x ^ (x >> shift if shift else 0)) & 131071
    occupied = Counter(map(slot, blocks))
    table = {}
    misses = 0
    for rip in samples:
        key = slot(rip)
        if table.get(key) != rip:
            misses += 1
            table[key] = rip
    print("shift", shift, "occupied", len(occupied), "repeat_miss", misses - len(hits))
    for rip, n in hits.most_common(10):
        print(f"{rip:x} samples={n} rows={blocks[rip]} bucket={occupied[slot(rip)]}")
