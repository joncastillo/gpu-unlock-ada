"""Generate private host-test fixtures from two matching v0.6 ASUS captures."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

ROLES = {
    'a015d52f55fa6441414458e2b699ba2edcb53f03b001ac6367e45bcd908c418e': 'EDID',
    '77632902f0ceb0ba2848200f396ab61eacd7910e9cce7c535f65d6cdbe2b6c32': 'NV',
    '3f4c4ea26023ddf00990b59385d0fcf3139acb583c70406828777cdceab8cecb': 'COMBO',
    'b4a41c1890ebe3ede3dbc1d378251d6cd298affb879a1a24ab75aa65674db089': 'OUT',
    'e5e68f0856c6e932da9bf3c680bac955dbf180eb083da78b64007388d89e24a7': 'GFX',
}


def load(path):
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    if data.get('schema') != 4 or data.get('probe_version') != '0.6.0':
        raise ValueError(f'{path}: expected schema-4 v0.6 capture')
    if data.get('target_profile') != 'asus-rtx4090-889a' or not data.get('unique_expected_identity_observed'):
        raise ValueError(f'{path}: wrong target')
    platform = data.get('platform', {})
    if platform.get('complete') is not True or platform.get('related_handle_count') != 5:
        raise ValueError(f'{path}: incomplete platform closure')
    return data


def agent_map(data):
    result = {}
    for agent in data['platform']['gpu_agents']:
        code = agent.get('code') or {}
        digest = code.get('loaded_sha256')
        if digest not in ROLES or code.get('hex') is None:
            raise ValueError('Unknown or incomplete related driver')
        raw = bytes.fromhex(code['hex'])
        if hashlib.sha256(raw).hexdigest() != digest or len(raw) != code['length']:
            raise ValueError('Driver code hash mismatch')
        result[ROLES[digest]] = (agent, raw)
    if set(result) != set(ROLES.values()):
        raise ValueError('Expected all five driver roles')
    return result


def stable_signature(data):
    roles = agent_map(data)
    handles = data['platform']['handles']
    pci = data['platform']['target']
    console = data['platform']['conout']
    primary_path = data['gops'][0]['path']['hex']
    primary = next(h['id'] for h in handles if h.get('path') == primary_path)
    child_edges = [e for e in handles[pci]['active_opens'] if e['protocol'] == '916e57093f6dd2118e3900a0c969723b']
    children = {e['controller'] for e in child_edges}
    aggregate = next(e['controller'] for e in handles[primary]['active_opens']
                     if e['protocol'] == 'dea94290dc23384a96fb7aded080516a' and e['attributes'] == '0x00000008')
    role_agents = {a['agent'] for a, _ in roles.values()}
    core_handles = {pci, console, aggregate, *children}
    core_edges = []
    for handle in handles:
        for edge in handle['active_opens']:
            if handle['id'] in core_handles or edge['agent'] in role_agents:
                core_edges.append((handle['id'], edge['protocol'], edge['agent'], edge['controller'],
                                   edge['attributes'], edge['count']))
    return (
        data['config256'], data['physical_prom']['sha256'],
        tuple((name, a['version'], a['image_bytes'], a['code_type'], a['stop_rva'],
               a['file_path'], a['code']['rva'], a['code']['length'], a['code']['loaded_sha256'])
              for name, (a, _) in sorted(roles.items())),
        tuple((d.get('path'), tuple((e['protocol'], e['attributes'], e['count'])
                                    for e in d['active_opens']))
              for d in data['platform']['handles'] if d.get('gpu_descendant')),
        tuple(core_edges),
    )


def guid_initializer(raw_hex):
    raw = bytes.fromhex(raw_hex)
    a, b, c = struct.unpack_from('<IHH', raw)
    tail = ','.join(f'0x{x:02x}' for x in raw[8:])
    return f'{{0x{a:08x},0x{b:04x},0x{c:04x},{{{tail}}}}}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('captures', nargs=2, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    first, second = map(load, args.captures)
    if stable_signature(first) != stable_signature(second):
        raise ValueError('Captures disagree on the exact ASUS release profile')
    data = second
    roles = agent_map(data)
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    prom = bytes.fromhex(data['physical_prom']['hex'])
    if len(prom) != 1024 * 1024 or hashlib.sha256(prom).hexdigest() != data['physical_prom']['sha256']:
        raise ValueError('Physical PROM bytes do not match the capture digest')
    (out / 'prom.bin').write_bytes(prom)
    lines = ['/* Generated private fixture. Do not commit. */', '#pragma once']
    handles = data['platform']['handles']
    lines.append(f'#define FX_HANDLE_COUNT {len(handles)}U')
    lines.append(f'#define FX_EDGE_COUNT {data["platform"]["edge_count"]}U')
    pci = data['platform']['target']
    console = data['platform']['conout']
    primary_path = data['gops'][0]['path']['hex']
    primary = next(h['id'] for h in handles if h.get('path') == primary_path)
    device_path_guid = '916e57093f6dd2118e3900a0c969723b'
    children = [e['controller'] for e in handles[pci]['active_opens']
                if e['protocol'] == device_path_guid and e['attributes'] == '0x00000008']
    if len(children) != 2 or primary not in children:
        raise ValueError('Expected two NVIDIA display children')
    sibling = next(x for x in children if x != primary)
    gop_guid = 'dea94290dc23384a96fb7aded080516a'
    aggregate = next(e['controller'] for e in handles[primary]['active_opens']
                     if e['protocol'] == gop_guid and e['attributes'] == '0x00000008')
    lines += [f'#define FX_PCI {pci}U', f'#define FX_PRIMARY {primary}U',
              f'#define FX_SIBLING {sibling}U', f'#define FX_AGG {aggregate}U',
              f'#define FX_CONSOLE {console}U']
    for role, (agent, raw) in sorted(roles.items()):
        lines.append(f'#define FX_{role}_AGENT {agent["agent"]}U')
        lines.append(f'#define FX_{role}_IMAGE {agent["image_handle"]}U')
        (out / f'{role.lower()}-code.bin').write_bytes(raw)
    lines.append('static const UINT32 FxConfig[64]={')
    config = bytes.fromhex(data['config256'])
    config_words = struct.unpack('<64I', config)
    lines.append(','.join(f'0x{x:08x}U' for x in config_words) + '};')
    with (out / 'config.txt').open('w', encoding='ascii', newline='\n') as stream:
        for index in range(0, 64, 4):
            stream.write(f'config[{index*4:02x}]={config_words[index]:08x} {config_words[index+1]:08x} '
                         f'{config_words[index+2]:08x} {config_words[index+3]:08x}\n')
    path_bytes = bytearray()
    refs = []
    for handle in handles:
        path = handle.get('path')
        if path is not None:
            raw = bytes.fromhex(path); refs.append((handle['id'], len(path_bytes), len(raw))); path_bytes.extend(raw)
    lines.append('typedef struct {UINTN handle,offset,length;} FX_PATH_REF;')
    lines.append('static const UINT8 FxPathBytes[]={'+','.join(str(x) for x in path_bytes)+'};')
    lines.append('static const FX_PATH_REF FxPaths[]={'+','.join(f'{{{h}U,{o}U,{n}U}}' for h,o,n in refs)+'};')
    edges = []
    for handle in handles:
        for edge in handle['active_opens']:
            if edge['agent'] is None or edge['controller'] is None:
                raise ValueError('Unexpected incomplete active edge')
            edges.append((handle['id'], edge))
    if len(edges) != data['platform']['edge_count']:
        raise ValueError('Edge count mismatch')
    lines.append('typedef struct {UINTN handle,agent,controller;EFI_GUID protocol;UINT32 attributes,count;} FX_EDGE;')
    lines.append('static const FX_EDGE FxEdges[]={')
    for handle, edge in edges:
        lines.append(f'{{{handle}U,{edge["agent"]}U,{edge["controller"]}U,{guid_initializer(edge["protocol"])},{int(edge["attributes"],16)}U,{edge["count"]}U}},')
    lines.append('};')
    (out / 'asus_capture_fixture.h').write_text('\n'.join(lines) + '\n', encoding='ascii')
    print(f'Generated {len(edges)} edges, {len(refs)} paths and five code fixtures.')


if __name__ == '__main__':
    main()
