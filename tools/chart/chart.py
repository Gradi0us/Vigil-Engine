"""Render results.json with one record per release. Cite each reading separately."""
import argparse
import json
import math

from pathlib import Path
from xml.etree import ElementTree as ET

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1] / 'docs' / 'img'
FIELDS = ('release', 'device', 'game', 'duration', 'scene')
METRICS = dict(average_fps='Average FPS', minimum_fps='Lowest one-second FPS',
               ram_gib='Game memory while moving (GiB)', writes_mb='Storage writes per run (MB)')
THEMES = {
    'light': ('#eef3f8', '#ffffff', '#14243a', '#076d68'),
    'dark': ('#101822', '#1c2939', '#f2f7fc', '#59ddc5'),
}


def present(value):
    return isinstance(value, str) and bool(value.strip())


def validate(rows):
    if not isinstance(rows, list) or not rows:
        raise ValueError('Expected a nonempty list of releases')
    for i, row in enumerate(rows, 1):
        if not isinstance(row, dict):
            raise ValueError(f'Row {i} must be an object')
        for k in FIELDS:
            if k not in row or (row[k] is not None and not present(row[k])):
                raise ValueError(f'Row {i}: invalid {k}')
        for key in METRICS:
            item = row.get(key)
            where = f'Row {i}, {key}'
            if not isinstance(item, dict) or not {'value', 'source'} <= item.keys():
                raise ValueError(f'{where}: value and source required')
            v = item['value']
            if v is None:
                continue
            if type(v) not in (int, float) or not math.isfinite(v) or v < 0:
                raise ValueError(f'{where}: expected a finite nonnegative number')
            if not present(item['source']):
                raise ValueError(f'{where}: missing source')
            if not all(present(row[k]) for k in FIELDS):
                raise ValueError(f'{where}: incomplete run details')


def render(rows, theme):
    validate(rows)
    bg, card, ink, accent = THEMES[theme]
    dark = theme == 'dark'
    muted, rule, warm = (('#a8bfd1', '#314356', '#ffb575') if dark else
                         ('#415973', '#dbe4ed', '#a64010'))
    root = ET.Element('svg', xmlns='http://www.w3.org/2000/svg', role='img',
                      width='960', **{'font-family': 'Arial, Helvetica, sans-serif'})
    ET.SubElement(root, 'title').text = 'Vigil PC performance by release'
    ET.SubElement(root, 'desc').text = 'Frame rate, sample duration and memory. Values with no measurement stay blank.'

    def box(x, y, w, h, fill, radius=0):
        return ET.SubElement(root, 'rect', x=str(x), y=str(y), width=str(w),
                             height=str(h), fill=fill, rx=str(radius))

    def label(x, y, text, size=16, color=ink, bold=False, end=False):
        ET.SubElement(root, 'text', x=str(x), y=str(y), fill=color, **{
            'font-size': str(size), 'font-weight': '700' if bold else '400',
            'text-anchor': 'end' if end else 'start'
        }).text = str(text)

    box(0, 0, 960, '100%', bg, 18)
    first = rows[0]
    label(28, 42, first['game'] or 'not measured', 25, ink, True)
    label(932, 40, first['device'] or 'not measured', 17, muted, end=True)
    label(28, 73, first['scene'] or 'not measured', 16, muted)
    top = 128
    box(20, 91, 920, 43 + 62 * len(rows), card, 14)
    for x, title, end in [(38, 'BUILD', False), (246, 'AVERAGE FPS', False),
                          (652, 'LOWEST 1 s', True), (774, 'PSS', True), (919, 'WRITES', True)]:
        label(x, 118, title, 13, muted, True, end)
    maximum = max(30, max(r['average_fps']['value'] or 0 for r in rows))
    for i, row in enumerate(rows):
        y = top + i * 62
        box(38, y, 881, 1, rule)
        name = row['release'] or 'not measured'
        label(38, y + 26, name.split(' (')[0], 18, accent if i == 0 else ink, True)
        label(38, y + 47, row['duration'] or 'not measured', 14, muted)
        for key, x, unit in [('average_fps', 510, ''), ('minimum_fps', 652, ''),
                             ('ram_gib', 774, ' GiB'), ('writes_mb', 919, ' MB')]:
            item = row[key]
            v = item['value']
            if v is None:
                label(x, y + 36, 'not measured', 14, muted, end=True)
                continue
            if key == 'average_fps':
                box(246, y + 24, 194, 13, rule, 6)
                box(246, y + 24, round(194 * v / maximum, 2), 13, accent if i == 0 else muted, 6)
            text = str(v) if unit else f'{v:.1f}'
            label(x, y + 38, text + unit, 19, ink, True, True)
            ET.SubElement(root[-1], 'title').text = item['source']

    y = top + len(rows) * 62 + 24
    detail = first.get('trace')
    if detail:
        fps = detail['fps']
        heat = detail['surface_c']
        if len(fps) < 2 or len(heat) < 2 or not all(type(v) in (int, float) and
                math.isfinite(v) and v >= 0 for v in fps + heat):
            raise ValueError('Expected finite trace data')
        if abs(sum(fps) / len(fps) - first['average_fps']['value']) > .01 or min(fps) != first['minimum_fps']['value']:
            raise ValueError('Trace and FPS summary disagree')
        ts = detail['sample_s']
        if len(ts) != len(heat) or ts != sorted(set(ts)) or not all(isinstance(t,(int,float)) and math.isfinite(t) for t in ts):
            raise ValueError('Invalid thermal sample times')
        box(20, y, 920, 152, card, 14)
        label(38, y + 29, first['release'] + '   /   Presented frames per second', 16, ink, True)
        label(531, y + 29, 'Phone surface temperature', 16, ink, True)
        label(918, y + 29, f'{heat[0]:.1f} → {heat[-1]:.1f} °C', 15, warm, True, True)
        for x, xs, values, color in [(40, list(range(1, len(fps) + 1)), fps, accent),
                                     (532, ts, heat, warm)]:
            lo, hi = math.floor(min(values)) - 1, math.ceil(max(values)) + 1
            for tick in [lo, hi]:
                py = y + (112 if tick == lo else 53)
                box(x + 31, py, 352, 1, rule)
                label(x, py + 5, tick, 14, muted)
            points = [(x + 31 + 352 * (t - xs[0]) / (xs[-1] - xs[0]),
                       y + 112 - (v - lo) * 59 / (hi - lo)) for t, v in zip(xs, values)]
            ET.SubElement(root, 'polyline', fill='none', stroke=color,
                          points=' '.join(f'{a:.1f},{b:.1f}' for a, b in points),
                          **{'stroke-width': '3', 'stroke-linejoin': 'round'})
            for a, b in points:
                ET.SubElement(root, 'circle', cx=f'{a:.1f}', cy=f'{b:.1f}', r='3.7', fill=color)
            label(x + 31, y + 136, '1 s' if x == 40 else 'Start', 13, muted)
            label(x + 383, y + 136, f'{len(fps)} s' if x == 40 else 'End', 13, muted, end=True)
        y += 160
    label(28, y + 22, 'Frame generation off   ·   Whole-device writes   ·   Different sample lengths limit comparisons', 15, muted)
    height = y + 44
    root.set('height', str(height))
    root.set('viewBox', f'0 0 960 {height}')
    return ET.tostring(root, encoding='unicode') + '\n'

def self_test():
    row = dict.fromkeys(FIELDS, 'Test & <sample>')
    row.update({k: dict(value=None, source=None) for k in METRICS})
    for theme in THEMES:
        missing = ET.fromstring(render([dict(row, **dict.fromkeys(FIELDS))], theme))
        assert ''.join(missing.itertext()).count('not measured') == len(FIELDS) + len(METRICS)
        empty = ET.fromstring(render([row], theme))
        assert list(empty.itertext()).count('not measured') == 4
        assert not empty.findall(".//{*}rect[@height='13']")
        other = dict(row, average_fps=dict(value=2, source='test:1'),
                     minimum_fps=dict(value=0, source='test:2'))
        third = dict(row, average_fps=dict(value=1, source='test:3'),
                     ram_gib=dict(value=4, source='test:4'))
        svg = ET.fromstring(render([row, other, third], theme))
        bars = svg.findall(".//{*}rect[@height='13']")
        assert [float(b.get('width')) for b in bars] == [194, 12.93, 194, 6.47]
        detail = dict(other, trace=dict(fps=[0, 4], sample_s=[0, 2], surface_c=[27, 28]))
        assert len(ET.fromstring(render([detail], theme)).findall(".//{*}polyline")) == 2
        try:
            render([dict(detail, average_fps=dict(value=4, source='bad'))], theme)
        except ValueError:
            pass
        else:
            raise AssertionError('Inconsistent FPS trace')
    for invalid in (dict(value=None), dict(value=0, source=None),
                    dict(value=1, source=' '), dict(value=-1, source='test'),
                    dict(value=float('nan'), source='test')):
        try:
            validate([dict(row, minimum_fps=invalid)])
        except ValueError:
            continue
        raise AssertionError(invalid)
    print('Self-test passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true')
    if parser.parse_args().self_test:
        self_test()
    else:
        try:
            results = json.loads((HERE / 'results.json').read_text(encoding='utf8'))
            validate(results)
            OUT.mkdir(parents=True, exist_ok=True)
            for name in THEMES:
                (OUT / f'results-{name}.svg').write_text(render(results, name), encoding='utf8')
        except (ValueError, OSError, OverflowError) as error:
            parser.error(str(error))
