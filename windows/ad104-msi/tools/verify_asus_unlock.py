"""Verify the ASUS write-enabled EFI and its exact build mode."""
from pathlib import Path
import struct


def require(value, message):
    if not value:
        raise ValueError(message)


def validate_pe(data):
    require(len(data) >= 64 and data[:2] == b'MZ', 'Missing DOS header')
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    require(pe + 264 <= len(data) and data[pe:pe+4] == b'PE\0\0', 'Invalid PE header')
    machine, sections = struct.unpack_from('<HH', data, pe + 4)
    require(machine == 0x8664 and 1 <= sections <= 16, 'Invalid machine or sections')
    opt = pe + 24
    require(struct.unpack_from('<H', data, opt)[0] == 0x20b and struct.unpack_from('<H', data, opt+68)[0] == 10,
            'Expected x64 EFI application')
    for slot in (1, 9, 14):
        require(struct.unpack_from('<II', data, opt+112+slot*8) == (0, 0), 'Forbidden PE directory')
    require(struct.unpack_from('<II', data, opt+112+5*8)[0] != 0, 'Relocations required')


def main():
    root = Path(__file__).resolve().parents[1]
    validate_pe((root/'build/ASUS-4090-UNLOCK-EXPERIMENTAL.EFI').read_bytes())
    build = (root/'Build-Asus-Unlock.ps1').read_text()
    for required in ('-DGU_ASUS_AD102_PROFILE', '-DGU_AD104_TRANSACTION',
                     'vendor/unlock_610.c', 'test-asus-transaction.exe', 'test-asus-release-unlock.exe'):
        require(required in build, 'Missing unlock build gate: ' + required)
    require('-DGU_ASUS_RELEASE_CANARY' not in build, 'Canary mode leaked into write build')
    app = (root/'asus_app.c').read_text()
    require('gpu_unlock_610_unlock' in app and '.device=0x2684' in app, 'Wrong transaction target')
    boot = (root/'asus_boot_io.c').read_text()
    for prompt in ('TENSOR UNLOCK IS ARMED', 'There is NO TIMEOUT', '[ ENTER ]', '[ M     ]',
                   '08200f18a36886090b914d5e5b4012e633fd691860e5769ddb9ca89e75d1d51a', 'for(;;)'):
        require(prompt in boot, 'Write-enabled operator choice missing: ' + prompt)
    profile = (root/'asus_profile.c').read_text()
    for pin in ('c88754a5c9d7fc04de2a8d7b34f9ad245517cea39e2d58c0f1d71fe3298bfae7',
                '0x192000a1', '0x5ff4', '0x5cf3ff0'):
        require(pin in profile, 'Missing ASUS profile pin: ' + pin)
    print('PASS: ASUS write EFI PE; exact AD102 transaction mode, target and profile pins')


if __name__ == '__main__':
    main()
