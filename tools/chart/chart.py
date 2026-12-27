"""Render results.json with one record per release. Cite each reading separately."""
import argparse
import json
import math
import textwrap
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
    root = ET.Element('svg', xmlns='http://www.w3.org/2000/svg', role='img',
                      width='400', **{'font-family': 'Arial, sans-serif'})
    ET.SubElement(root, 'title').text = 'Vigil PC performance by release'
    ET.SubElement(root, 'rect', width='100%', height='100%', fill=bg)

    def label(x, y, text, size=17, bold=False):
        ET.SubElement(root, 'text', x=str(x), y=str(y), fill=ink, **{
            'font-size': str(size), 'font-weight': '700' if bold else '400'
        }).text = text

    y = 30
    label(16, y, 'Vigil PC', 23, True)
    for i, row in enumerate(rows, 1):
        for key in FIELDS:
            if i > 1 and key != 'release' and row[key] == rows[0][key]:
                continue  # cùng điều kiện với dòng đầu
            value = row[key] or 'not measured'
            prefix = f'[{i}] Release' if key == 'release' else key.title()
            for part in textwrap.wrap(f'{prefix}: {value}', width=26):
                y += 23
                label(16, y, part, 16, key == 'release')
        y += 10

    for key, title in METRICS.items():
        y += 10
        ET.SubElement(root, 'rect', x='8', y=str(y), width='384', rx='12',
                      height=str(56 + 60 * len(rows)), fill=card)
        y += 32
        label(22, y, title, 20, True)
        maximum = max(row[key]['value'] or 0 for row in rows)
        for i, row in enumerate(rows, 1):
            item = row[key]
            value = item['value']
            y += 31
            label(22, y, f'[{i}]')
            label(77, y, 'not measured' if value is None else str(value), 17, True)
            if value is not None:
                width = 356 * (value / maximum) if maximum else 0
                bar = ET.SubElement(root, 'rect', x='22', y=str(y + 9),
                                    width=str(width), height='13', rx='4', fill=accent)
                ET.SubElement(bar, 'title').text = item['source']
            y += 29
        y += 24
    root.set('height', str(y + 10))
    root.set('viewBox', f'0 0 400 {y + 10}')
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
        assert [float(b.get('width')) for b in bars] == [356, 178, 0, 356]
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
