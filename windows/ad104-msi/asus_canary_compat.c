/* SPDX-License-Identifier: GPL-2.0-only */
/* Minimal read-only compatibility surface for the ASUS release canary. */
#include "compat/compat.h"

GU_ASSET GuAssets[5];

VOID GuCopyFromIo(VOID *destination,const VOID *source,size_t bytes) {
  UINT64 address=(UINTN)source,offset;UINTN done=0;
  memset(destination,0,bytes);
  if(Gu.fault||address<Gu.bar_base||address-Gu.bar_base>Gu.bar_size||
     bytes>Gu.bar_size-(address-Gu.bar_base)){Gu.fault=TRUE;return;}
  offset=address-Gu.bar_base;
  while(done<bytes) {
    UINTN count=bytes-done<1024?bytes-done:1024;
    if(EFI_ERROR(Gu.pci->Mem.Read(Gu.pci,EfiPciIoWidthUint8,0,offset+done,count,(UINT8 *)destination+done))) {
      Gu.fault=TRUE;return;
    }
    done+=count;
  }
}
