# Read-only Ada UEFI probe

v0.5 diagnostic source. v0.4 captured the AD104 reference board. It reads PCI configuration, bounded PROM/register data, paths, protocol ownership and selected loaded driver code. It writes JSON to its own USB only; it does not unlock, write GPU MMIO, change BME, release graphics drivers or edit boot variables.

BAR0 reads run only for one exact card from `Targets` in `src/core.c`, at PCI 0:1:0.0, revision a1, with memory decode on and bus mastering off:

| Profile | Card | PMC_BOOT_0 | BAR0 | Hardware capture |
|---|---|---|---|---|
| `msi-rtx4070ti-5132` | `10de:2782`, `1462:5132` | `0x194000a1` | pinned `0x80000000` | yes (v0.4) |
| `asus-rtx4090-889a` | `10de:2684`, `1043:889a` | `0x192000a1` | firmware-assigned 32-bit BAR, 16 MiB, descriptor-confirmed | none yet |

A target entry permits capture only. It does not admit a card to the unlock port, whose profile stays MSI AD104-only.

Build using `Build.ps1 -Python python -VcVars <path-to-vcvars64.bat>`. Output: `build/AD104-PROBE.EFI`. A new build manifest is not hardware qualification. Preserve previous USB boot files before manually deploying a reviewed probe. No formatter/automatic installer is provided.

Captures contain full proprietary ROM/loaded code and local details. Do not commit or publish raw captures. The parent port's `tools/extract_private_capture.py` extracts matching private test inputs. Other code/ROM profiles require separate review, not a bypassed check.

MIT licence in `LICENSE.txt`; EDK II and related notices in `THIRD_PARTY.md`. PE-validator copyright/licence remains in its source.
