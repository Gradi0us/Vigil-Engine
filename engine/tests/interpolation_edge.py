"""Chạy tập lệnh SPIR-V của cặp shader UV sau tối ưu, không cần GPU."""
from pathlib import Path
import re
import struct
import sys


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def program(stage):
    header = Path(__file__).resolve().parents[2] / 'android/khronos/spirv/unified1/spirv.h'
    names = dict((int(v), k) for k, v in re.findall(r'SpvOp(\w+) = (\d+)', header.read_text()))
    data = (Path(sys.argv[1]) / ('uv-4-1-%d-1.spv' % stage)).read_bytes()
    words = struct.unpack('<%dI' % (len(data) // 4), data)
    i = 5
    while i < len(words):
        size = words[i] >> 16
        if not size or i + size > len(words):
            raise ValueError(i)
        yield names[words[i] & 65535], words[i+1:i+size]
        i += size


def run(code, inputs):
    values, io, outputs = {}, {}, {}
    float_type = None
    body = False
    for op, w in code:
        if op == 'Decorate' and w[1] in (11, 30):  # BuiltIn, Location
            io[w[0]] = w[1:]
        elif op == 'TypeFloat':
            float_type = w[0]
        elif op == 'Constant':
            values[w[1]] = struct.unpack('<f', struct.pack('<I', w[2]))[0] if w[0] == float_type else w[2]
        elif op == 'Label':
            body = True
        elif op == 'Return':
            return outputs
        elif op == 'Store':
            outputs[io[w[0]]] = values[w[1]]
        elif body:
            _, result, a, *args = w
            if op == 'Load':
                x = inputs[io[a]]
            elif op == 'Bitcast':
                x = values[a]
            elif op == 'CompositeConstruct':
                x = tuple(values[k] for k in w[2:])
            elif op == 'CompositeExtract':
                x = values[a][args[0]]
            elif op == 'ConvertUToF':
                x = f32(values[a])
            elif op == 'ConvertSToF':
                x = f32((values[a] + 2**31) % 2**32 - 2**31)
            elif op == 'Select':
                x = values[args[0] if values[a] else args[1]]
            elif op == 'ExtInst' and args[0] == 81:  # NClamp
                x = max(values[args[2]], min(values[args[1]], values[args[3]]))
            else:
                p, q = values[a], values[args[0]]
                if op == 'IAdd':
                    x = p + q
                elif op == 'ISub':
                    x = p - q
                elif op == 'IEqual':
                    x = p == q
                elif op == 'FOrdGreaterThanEqual':
                    x = p >= q
                elif op == 'FMul':
                    x = tuple(f32(u*v) for u, v in zip(p, q)) if isinstance(p, tuple) else f32(p*q)
                elif op == 'VectorTimesScalar':
                    x = tuple(f32(u*q) for u in p)
                else:
                    raise ValueError(op)
            values[result] = x
    raise ValueError('Thiếu Return')


vs, ps = list(program(0)), list(program(1))
vertices = [run(vs, {(11, 42): i, (11, 4424): 0}) for i in range(3)]
for i, vertex in enumerate(vertices):
    w = i + 1
    if vertex[11, 0] != ((3 if i == 1 else -1)*w, (-3 if i == 2 else 1)*w, .5*w, w):
        raise ValueError(vertex)
    if vertex[30, 1] != (4 if i == 1 else 0, 0, 0, 0):
        raise ValueError(vertex)

for width, height in ((1280, 720), (858, 482)):
    for y in range(height):
        for x in range(width//2-2, width//2+2):
            a, b = (x+.5)/(2*width), (y+.5)/(2*height)
            weights = [t/v[11, 0][3] for t, v in zip((1-a-b, a, b), vertices)]
            inv = f32(sum(weights))
            u = f32(sum(t*v[30, 1][0] for t, v in zip(weights, vertices))/inv)
            color = run(ps, {(11, 15): (x+.5, y+.5, .5, inv), (30, 1): (u, 0, 0, 0)})[30, 0]
            if color != (float(x >= width//2), 0, 0, 1):
                raise ValueError((width, height, x, y, color))
    print('OK %dx%d edge=%d' % (width, height, width//2))
