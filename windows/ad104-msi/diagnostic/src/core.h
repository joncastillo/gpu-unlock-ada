/* SPDX-License-Identifier: MIT */
#ifndef AD104_CORE_H
#define AD104_CORE_H
#include <Uefi.h>

#define PROBE_VERSION "0.6.0"
#define PROBE_DP_MAX 4096u
#define PROBE_ROM_MAX (4u * 1024u * 1024u)
#define PROBE_CACHED_ROM_EXPORT_MAX (1024u * 1024u)
typedef struct { CHAR8 *data; UINTN cap, len; BOOLEAN failed; } TEXT;
typedef struct {
    const CHAR8 *name;
    UINT16 device, subsystem_vendor, subsystem_device;
    UINT32 chip;             /* Expected PMC_BOOT_0 */
    UINT32 bar0;             /* Required BAR0 value; 0 accepts a firmware-assigned base */
    UINT32 cached_rom_bytes; /* Exact export size; 0 accepts up to PROBE_CACHED_ROM_EXPORT_MAX */
} PROBE_TARGET;
void TextInit(TEXT *t, CHAR8 *data, UINTN cap);
void TextPut(TEXT *t, const CHAR8 *s);
void TextDec(TEXT *t, UINT64 value);
void TextHex(TEXT *t, UINT64 value, UINTN digits);
void TextBytes(TEXT *t, const UINT8 *p, UINTN length);
UINT16 Read16(const UINT8 *p);
UINT32 Read32(const UINT8 *p);
UINT64 Read64(const UINT8 *p);
BOOLEAN BytesEqual(const VOID *a, const VOID *b, UINTN n);
BOOLEAN DpMeasure(const UINT8 *p, UINTN cap, UINTN *length, BOOLEAN *multi);
BOOLEAN DpParent(const UINT8 *parent, UINTN plen, const UINT8 *child, UINTN clen);
BOOLEAN DpHasUsb(const UINT8 *path, UINTN length);
BOOLEAN TargetDevice(const UINT8 *config);
const PROBE_TARGET *FindTarget(const UINT8 *config, UINTN length);
BOOLEAN ExactTarget(const UINT8 *config, UINTN length);
BOOLEAN CachedRomExportable(const PROBE_TARGET *target, UINT64 size);
BOOLEAN RomPcirValid(const UINT8 *rom, UINTN size, UINT16 vendor, UINT16 device);
void Sha256(const UINT8 *p, UINTN n, UINT8 result[32]);
#endif
