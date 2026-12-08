"""Verify that the ASUS handoff canary is an EFI image built without unlock objects."""
from pathlib import Path
import re
import struct


def require(value, message):
    if not value:
        raise ValueError(message)


def validate_pe(data):
    require(len(data) >= 64 and data[:2] == b'MZ', 'Missing DOS header')
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    require(pe + 264 <= len(data) and data[pe:pe+4] == b'PE\0\0', 'Invalid PE header')
    machine, sections = struct.unpack_from('<HH', data, pe + 4)
    require(machine == 0x8664 and 1 <= sections <= 16, 'Invalid machine or section count')
    optional_size = struct.unpack_from('<H', data, pe + 20)[0]
    opt = pe + 24
    require(optional_size >= 240 and opt + optional_size + sections * 40 <= len(data), 'Truncated PE')
    require(struct.unpack_from('<H', data, opt)[0] == 0x20b, 'Expected PE32+')
    require(struct.unpack_from('<H', data, opt + 68)[0] == 10, 'Expected EFI application')
    for slot, label in ((1, 'imports'), (9, 'TLS'), (14, 'CLR')):
        require(struct.unpack_from('<II', data, opt + 112 + slot * 8) == (0, 0), label + ' forbidden')
    require(struct.unpack_from('<II', data, opt + 112 + 5 * 8)[0] != 0, 'Relocations required')


def main():
    root = Path(__file__).resolve().parents[1]
    image = (root / 'build/ASUS-4090-RELEASE-CANARY.EFI').read_bytes()
    validate_pe(image)
    build = (root / 'Build-Asus-Canary.ps1').read_text()
    require('vendor/unlock_610.c' not in build and 'vendor_prep_610' not in build,
            'Unlock transaction object included')
    require('-DGU_AD104_TRANSACTION' not in build and '-DGU_ASUS_RELEASE_CANARY' in build,
            'Canary compile mode changed')
    app = (root / 'asus_app.c').read_text()
    require('#ifdef GU_ASUS_RELEASE_CANARY' in app and 'RELEASE CANARY OK' in app,
            'Canary application branch missing')
    release = (root / 'asus_release.c').read_text()
    require(release.count('DisconnectController(') == 1,
            'Unexpected release callback count')
    for source in ('asus_app.c', 'asus_boot_io.c', 'asus_release.c', 'asus_profile.c'):
        text = (root / source).read_text()
        require(not re.search(r'->Mem\s*\.\s*Write|->Pci\s*\.\s*Write', text),
                source + ': direct GPU/PCI write forbidden')
    print('PASS: ASUS release canary PE; no unlock objects; no direct GPU/PCI write call sites')


if __name__ == '__main__':
    main()
