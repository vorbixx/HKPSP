"""Add Unity prewarm durations to the high half of staged HAP1 flags."""
import json
from pathlib import Path
import struct
import sys


def ticks(looping, prewarm, duration):
    return min(3600, max(0, round(duration * 60))) if looping and prewarm else 0


def authored(directory, emitters):
    for row in emitters:
        system = json.loads((directory / row['system']).read_text())
        yield (system['m_EmissionModule']['m_RateOverTime']['m_Scalar'],
               ticks(system['m_Looping'], system['m_Prewarm'], system['m_LengthInSec']))


def patch_bank(data, candidates):
    magic, version, count, _, _, edges = struct.unpack_from('<4s5I', data)
    if magic != b'HAP1':
        raise ValueError('Expected HAP1')
    if not count:
        return data
    stride, prefix = {2: (556, 0), 3: (620, 64), 4: (572, 4), 5: (576, 4)}[version]
    if len(data) != 24 + count * stride + edges * 20:
        raise ValueError('Unexpected ambient layout')
    offsets = [24 + prefix + i * stride for i in range(count)]
    rates = [data[offset + 68:offset + 72] for offset in offsets]
    matches = [rows for rows in candidates if [struct.pack('<f', rate) for rate, _ in rows] == rates]
    if len(matches) != 1:
        raise ValueError(f'No unique ambient source for {rates}')
    result = bytearray(data)
    for offset, (_, duration) in zip(offsets, matches[0]):
        struct.pack_into('<H', result, offset + 14, duration)
    return bytes(result)


def stage(data, private):
    research = private / 'research'
    def derived(directory):
        report = json.loads((directory / 'ambient-particles.json').read_text())
        return list(authored(directory, report['derived']['emitters']))

    def update(path, candidates):
        original = path.read_bytes()
        encoded = patch_bank(original, candidates)
        if encoded != original:
            path.write_bytes(encoded)

    shared = data / 'ambient-particles.bin'
    if shared.exists():
        update(shared, [derived(research / 'ambient-particles')])
    for path in data.glob('deepnest-ambient-*.bin'):
        directory = research / 'deepnest-ambient-particles'
        banks = json.loads((directory / 'ambient-particles.json').read_text())['banks']
        update(path, [list(authored(directory, bank['emitters'])) for bank in banks
                      if path.stem == f"deepnest-ambient-{bank['zone']}"])
    zones = None
    for path in data.glob('scenes/*/room-particles.bin'):
        if path.stat().st_size == 24:
            continue
        if zones is None:
            zones = [derived(private / 'fungus-particles' / f'zone{zone}') for zone in (6, 7, 8, 9)]
        update(path, zones)


if __name__ == '__main__':
    stage(Path(sys.argv[1]), Path(sys.argv[2]) / '_private')
