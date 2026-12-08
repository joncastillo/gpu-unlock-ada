/* SPDX-License-Identifier: GPL-2.0-only */
/* USB log/assets only. Windows ESP is opened read-only. No boot variables. */
#include "boot_io.h"
#include "local/asus_boot_profile.h"
#include "compat/compat.h"
#include "format.h"
#include "profile.h"
#include "sha256.h"
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>

static EFI_SYSTEM_TABLE *Table;
static EFI_HANDLE Self,Windows,OwnVolume;
static EFI_FILE_PROTOCOL *Root,*Log;
static BOOLEAN Silent;
static EFI_GUID LoadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID,FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static EFI_GUID PathGuid=EFI_DEVICE_PATH_PROTOCOL_GUID,InfoGuid=EFI_FILE_INFO_ID;
static const EFI_GUID WindowsPartition=GU_WINDOWS_PARTITION_INITIALIZER;
static const CHAR16 WindowsName[]=L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi";

static BOOLEAN Inspect(const EFI_DEVICE_PATH_PROTOCOL *p,UINTN *size,BOOLEAN *usb,BOOLEAN *windows) {
  UINTN at=0,hd=0;*usb=FALSE;*windows=FALSE;
  if(!p)return FALSE;
  for(UINTN nodes=0;nodes<64&&at+4<=4096;nodes++) {
    UINTN n=p->Length[0]+((UINTN)p->Length[1]<<8);
    if(n<4||n>4096-at)return FALSE;
    if(p->Type==END_DEVICE_PATH_TYPE) {
      if(n!=4||p->SubType!=END_ENTIRE_DEVICE_PATH_SUBTYPE)return FALSE;
      *size=at+4;return TRUE;
    }
    if(p->Type==MESSAGING_DEVICE_PATH&&p->SubType==MSG_USB_DP&&n==sizeof(USB_DEVICE_PATH))*usb=TRUE;
    if(p->Type==MEDIA_DEVICE_PATH&&p->SubType==MEDIA_HARDDRIVE_DP) {
      if(n!=sizeof(HARDDRIVE_DEVICE_PATH)||++hd!=1)return FALSE;
      const HARDDRIVE_DEVICE_PATH *d=(const VOID *)p;
      if(d->MBRType==2&&d->SignatureType==2&&d->PartitionNumber==1&&d->PartitionStart==2048&&
         d->PartitionSize==204800&&!memcmp(d->Signature,&WindowsPartition,16))*windows=TRUE;
    }
    at+=n;p=(const VOID *)((const UINT8 *)p+n);
  }
  return FALSE;
}
VOID GuBootSay(const CHAR16 *text) {
  if(!Silent&&Table&&Table->ConOut&&Table->ConOut->OutputString)
    Table->ConOut->OutputString(Table->ConOut,(CHAR16 *)text);
}
#ifndef GU_ASUS_RELEASE_CANARY
static VOID GuBootColor(UINTN attribute,const CHAR16 *text) {
  if(!Silent&&Table&&Table->ConOut) {
    if(Table->ConOut->SetAttribute)(VOID)Table->ConOut->SetAttribute(Table->ConOut,attribute);
    GuBootSay(text);
  }
}
static VOID GuBootUnlockPrompt(VOID) {
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *out=Table?Table->ConOut:NULL;
  if(out&&out->ClearScreen)(VOID)out->ClearScreen(out);
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTCYAN,EFI_BLACK),
    L"\r\n"
    L"  +--------------------------------------------------------------------+\r\n"
    L"  |                   ASUS RTX 4090  /  TENSOR CORES                   |\r\n"
    L"  |                                                                    |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_YELLOW,EFI_BLACK),
    L"  |              #   #  #   #  #       ###    ###   #   #              |\r\n"
    L"  |              #   #  ##  #  #      #   #  #   #  #  #               |\r\n"
    L"  |              #   #  # # #  #      #   #  #      ###                |\r\n"
    L"  |              #   #  #  ##  #      #   #  #   #  #  #               |\r\n"
    L"  |               ###   #   #  #####   ###    ###   #   #              |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTCYAN,EFI_BLACK),
    L"  |                                                                    |\r\n"
    L"  +--------------------------------------------------------------------+\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTMAGENTA,EFI_BLACK),
    L"  |                       TENSOR UNLOCK IS ARMED                       |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_WHITE,EFI_BLACK),
    L"  |  This choice executes GPU firmware/MMIO writes and one FLR.        |\r\n"
    L"  |  There is NO TIMEOUT. Choose explicitly.                           |\r\n"
    L"  |                                                                    |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTGREEN,EFI_BLACK),
    L"  |  [ U     ]  UNLOCK, then start Windows                             |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_WHITE,EFI_BLACK),
    L"  |  [ ENTER ]  Start stock Windows (no unlock)                        |\r\n"
    L"  |  [ M     ]  Memory test (Memtest86+), no unlock                    |\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTCYAN,EFI_BLACK),
    L"  +--------------------------------------------------------------------+\r\n");
  GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK),
    L"\r\n"
    L"    Other keys are ignored.\r\n"
    L"    Recovery: power off and use Windows Boot Manager.\r\n");
}
#endif
VOID GuBootSilence(VOID){Silent=TRUE;}
VOID GuLog(const char *format,...) {
  CHAR8 buffer[2048];va_list args;va_start(args,format);
  size_t n=GuFormatV(buffer,sizeof(buffer),format,args);va_end(args);
  if(n==(size_t)-1||n>=sizeof(buffer)||!Log){Gu.fault=TRUE;return;}
  UINTN bytes=n;EFI_STATUS s=Log->Write(Log,&bytes,buffer);
  if(s!=EFI_SUCCESS||bytes!=n||Log->Flush(Log)!=EFI_SUCCESS)Gu.fault=TRUE;
}
VOID GuLogText(const char *text){GuLog("%s",text);}
BOOLEAN GuBootLogOpen(VOID){return Log!=NULL;}
EFI_STATUS GuBootOpen(EFI_HANDLE image,EFI_SYSTEM_TABLE *t) {
  if(Table)return EFI_ALREADY_STARTED;
  if(!image||!t||!t->BootServices)return EFI_INVALID_PARAMETER;
  Table=t;Self=image;
  EFI_BOOT_SERVICES *b=t->BootServices;EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs=NULL;EFI_DEVICE_PATH_PROTOCOL *path=NULL;
  EFI_STATUS s=b->HandleProtocol(image,&LoadedGuid,(VOID **)&loaded);
  if(s!=EFI_SUCCESS||!loaded||!loaded->DeviceHandle)return EFI_UNSUPPORTED;
  OwnVolume=loaded->DeviceHandle;s=b->HandleProtocol(OwnVolume,&PathGuid,(VOID **)&path);
  UINTN length=0;BOOLEAN usb=FALSE,windows=FALSE;
  if(s!=EFI_SUCCESS||!Inspect(path,&length,&usb,&windows)||!usb)return EFI_ACCESS_DENIED;
  s=b->HandleProtocol(OwnVolume,&FsGuid,(VOID **)&fs);if(s!=EFI_SUCCESS||!fs)return EFI_UNSUPPORTED;
  s=fs->OpenVolume(fs,&Root);if(s!=EFI_SUCCESS||!Root)return EFI_DEVICE_ERROR;
  EFI_FILE_PROTOCOL *dir=NULL;
  s=Root->Open(Root,&dir,L"\\AD102-ASUS",EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE|EFI_FILE_MODE_CREATE,EFI_FILE_DIRECTORY);
  if(s!=EFI_SUCCESS||!dir)return EFI_DEVICE_ERROR;
  for(UINTN slot=1;slot<=9999;slot++) {
    CHAR16 name[]=L"RUN0000.TXT";UINTN number=slot;
    for(UINTN at=7;at>3;){at--;name[at]=(CHAR16)('0'+number%10);number/=10;}
    EFI_FILE_PROTOCOL *existing=NULL;s=dir->Open(dir,&existing,name,EFI_FILE_MODE_READ,0);
    if(s==EFI_SUCCESS&&existing){s=existing->Close(existing);if(s!=EFI_SUCCESS)break;continue;}
    if(s!=EFI_NOT_FOUND)break;
    s=dir->Open(dir,&Log,name,EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE|EFI_FILE_MODE_CREATE,0);break;
  }
  EFI_STATUS closed=dir->Close(dir);if(s!=EFI_SUCCESS||!Log)return s==EFI_SUCCESS?EFI_OUT_OF_RESOURCES:s;
  if(closed!=EFI_SUCCESS)return closed;
  if(!b->SetWatchdogTimer)return EFI_UNSUPPORTED;
  return b->SetWatchdogTimer(0,0,0,NULL);
}
static EFI_STATUS ReadFile(EFI_FILE_PROTOCOL *root,const CHAR16 *name,UINTN expected,VOID **data) {
  *data=NULL;EFI_FILE_PROTOCOL *f=NULL;UINT64 info_words[128];UINTN info_bytes=sizeof(info_words);
  EFI_STATUS s=root->Open(root,&f,(CHAR16 *)name,EFI_FILE_MODE_READ,0);
  if(s!=EFI_SUCCESS||!f)return s==EFI_SUCCESS?EFI_DEVICE_ERROR:s;
  s=f->GetInfo(f,&InfoGuid,&info_bytes,info_words);
  EFI_FILE_INFO *info=(VOID *)info_words;
  if(s==EFI_SUCCESS&&(info_bytes<sizeof(EFI_FILE_INFO)||info_bytes>sizeof(info_words)||
     info->FileSize!=expected||(info->Attribute&EFI_FILE_DIRECTORY)))s=EFI_COMPROMISED_DATA;
  VOID *p=NULL;
  if(s==EFI_SUCCESS){p=GuAlloc(expected);if(!p)s=EFI_OUT_OF_RESOURCES;}
  for(UINTN at=0;s==EFI_SUCCESS&&at<expected;) {
    UINTN n=expected-at;if(n>1048576)n=1048576;UINTN wanted=n;
    s=f->Read(f,&n,(UINT8 *)p+at);if(s==EFI_SUCCESS&&n!=wanted)s=EFI_DEVICE_ERROR;at+=n;
  }
  if(s==EFI_SUCCESS){UINT8 tail;UINTN n=1;s=f->Read(f,&n,&tail);if(s==EFI_SUCCESS&&n)s=EFI_COMPROMISED_DATA;}
  EFI_STATUS closed=f->Close(f);if(s==EFI_SUCCESS)s=closed;
  if(s!=EFI_SUCCESS){GuFree(p);return s;}*data=p;return EFI_SUCCESS;
}
EFI_STATUS GuBootLoadAssets(VOID) {
  static const CHAR16 *names[]={L"\\AD104-ASSETS\\booter_load_ad102.bin",L"\\AD104-ASSETS\\v67-ad102-610.43.03-four-plm.bin",
    L"\\AD104-ASSETS\\gsp_ga10x.bin",L"\\AD104-ASSETS\\gsp_boot_ad102.bin",L"\\AD104-ASSETS\\gsp_boot_desc_ad102.bin"};
  static const char *full[]={"gpu-unlock/610.43.03/booter_load_ad102.bin","gpu-unlock/610.43.03/v67-ad102-610.43.03-four-plm.bin",
    "gpu-unlock/610.43.03/gsp_ga10x.bin","gpu-unlock/610.43.03/gsp_boot_ad102.bin","gpu-unlock/610.43.03/gsp_boot_desc_ad102.bin"};
  static const UINTN sizes[]={57672,64000,84277400,36864,84};
  if(!Root||Gu.started)return EFI_NOT_READY;
  for(UINTN i=0;i<5;i++) {
    VOID *p=NULL;EFI_STATUS s=ReadFile(Root,names[i],sizes[i],&p);
    if(s!=EFI_SUCCESS)return s;
    GuAssets[i].name=full[i];GuAssets[i].firmware=(struct firmware){sizes[i],p};
  }
  return GuAd104AssetsValid()?EFI_SUCCESS:EFI_CRC_ERROR;
}
EFI_STATUS GuBootLoadWindows(VOID) {
  if(Windows||!Table||Gu.started)return EFI_NOT_READY;
  EFI_BOOT_SERVICES *b=Table->BootServices;EFI_HANDLE *h=NULL,volume=NULL;UINTN count=0,matches=0,path_bytes=0;
  EFI_DEVICE_PATH_PROTOCOL *base=NULL;
  EFI_STATUS s=b->LocateHandleBuffer(ByProtocol,&FsGuid,NULL,&count,&h);
  if(s==EFI_SUCCESS&&(!h||!count||count>128))s=EFI_UNSUPPORTED;
  for(UINTN i=0;s==EFI_SUCCESS&&i<count;i++) {
    EFI_DEVICE_PATH_PROTOCOL *p=NULL;UINTN bytes=0;BOOLEAN usb=FALSE,windows=FALSE;
    if(b->HandleProtocol(h[i],&PathGuid,(VOID **)&p)==EFI_SUCCESS&&Inspect(p,&bytes,&usb,&windows)&&windows&&!usb) {
      matches++;volume=h[i];base=p;path_bytes=bytes;
    }
  }
  if(h)b->FreePool(h);
  if(s!=EFI_SUCCESS||matches!=1||volume==OwnVolume)return EFI_NOT_FOUND;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs=NULL;EFI_FILE_PROTOCOL *root=NULL;
  s=b->HandleProtocol(volume,&FsGuid,(VOID **)&fs);
  if(s==EFI_SUCCESS&&fs)s=fs->OpenVolume(fs,&root);else s=EFI_UNSUPPORTED;
  if(s!=EFI_SUCCESS||!root)return EFI_DEVICE_ERROR;
  VOID *bytes=NULL;s=ReadFile(root,WindowsName,3086848,&bytes);
  EFI_STATUS closed=root->Close(root);if(s==EFI_SUCCESS)s=closed;
  if(s==EFI_SUCCESS&&!GuHashMatches(bytes,3086848,"3f8a4cbbc97b89836df92c4895236be1fac4a127665420d90509e897a7298511"))s=EFI_CRC_ERROR;
  UINTN node_bytes=4+sizeof(WindowsName),total=path_bytes-4+node_bytes+4;
  UINT8 *path=NULL;
  if(s==EFI_SUCCESS){path=GuAlloc(total);if(!path)s=EFI_OUT_OF_RESOURCES;}
  if(s==EFI_SUCCESS) {
    memcpy(path,base,path_bytes-4);UINT8 *node=path+path_bytes-4;
    node[0]=MEDIA_DEVICE_PATH;node[1]=MEDIA_FILEPATH_DP;node[2]=(UINT8)node_bytes;node[3]=(UINT8)(node_bytes>>8);
    memcpy(node+4,WindowsName,sizeof(WindowsName));node+=node_bytes;
    node[0]=END_DEVICE_PATH_TYPE;node[1]=END_ENTIRE_DEVICE_PATH_SUBTYPE;node[2]=4;node[3]=0;
    s=b->LoadImage(FALSE,Self,(VOID *)path,bytes,3086848,&Windows);
  }
  GuFree(bytes);GuFree(path);
  if(s==EFI_SUCCESS) {
    EFI_LOADED_IMAGE_PROTOCOL *im=NULL;s=b->HandleProtocol(Windows,&LoadedGuid,(VOID **)&im);
    if(s==EFI_SUCCESS&&(!im||im->DeviceHandle!=volume))s=EFI_UNSUPPORTED;
  }
  GuLog("Windows image staged: status=%#llx matches=%zu SHA256 pinned\n",(unsigned long long)s,(size_t)matches);
  return s;
}
#ifndef GU_ASUS_RELEASE_CANARY
/* Memtest86+ 7.20 x64 from this USB volume only; size and SHA-256 pinned. Staged, not started. */
static EFI_HANDLE Memtest;
static const CHAR16 MemtestName[]=L"\\EFI\\memtest\\memtest64.efi";
static EFI_STATUS StageMemtest(VOID) {
  if(Memtest)return EFI_SUCCESS;
  if(!Table||!Root||!OwnVolume||Gu.started)return EFI_NOT_READY;
  EFI_BOOT_SERVICES *b=Table->BootServices;EFI_DEVICE_PATH_PROTOCOL *base=NULL;
  UINTN path_bytes=0;BOOLEAN usb=FALSE,windows=FALSE;
  EFI_STATUS s=b->HandleProtocol(OwnVolume,&PathGuid,(VOID **)&base);
  if(s!=EFI_SUCCESS||!Inspect(base,&path_bytes,&usb,&windows)||!usb)return EFI_ACCESS_DENIED;
  VOID *bytes=NULL;s=ReadFile(Root,MemtestName,157184,&bytes);
  if(s==EFI_SUCCESS&&!GuHashMatches(bytes,157184,"08200f18a36886090b914d5e5b4012e633fd691860e5769ddb9ca89e75d1d51a"))s=EFI_CRC_ERROR;
  UINTN node_bytes=4+sizeof(MemtestName),total=path_bytes-4+node_bytes+4;
  UINT8 *path=NULL;EFI_HANDLE image=NULL;
  if(s==EFI_SUCCESS){path=GuAlloc(total);if(!path)s=EFI_OUT_OF_RESOURCES;}
  if(s==EFI_SUCCESS) {
    memcpy(path,base,path_bytes-4);UINT8 *node=path+path_bytes-4;
    node[0]=MEDIA_DEVICE_PATH;node[1]=MEDIA_FILEPATH_DP;node[2]=(UINT8)node_bytes;node[3]=(UINT8)(node_bytes>>8);
    memcpy(node+4,MemtestName,sizeof(MemtestName));node+=node_bytes;
    node[0]=END_DEVICE_PATH_TYPE;node[1]=END_ENTIRE_DEVICE_PATH_SUBTYPE;node[2]=4;node[3]=0;
    s=b->LoadImage(FALSE,Self,(VOID *)path,bytes,157184,&image);
  }
  GuFree(bytes);GuFree(path);
  if(s==EFI_SUCCESS) {
    EFI_LOADED_IMAGE_PROTOCOL *im=NULL;s=b->HandleProtocol(image,&LoadedGuid,(VOID **)&im);
    if(s==EFI_SUCCESS&&(!im||im->DeviceHandle!=OwnVolume))s=EFI_UNSUPPORTED;
  }
  if(s==EFI_SUCCESS)Memtest=image;
  GuLog("Operator choice: M memory test; image staged: status=%#llx SHA256 pinned\n",(unsigned long long)s);
  return s;
}
#endif
EFI_STATUS GuBootChoose(BOOLEAN *unlock) {
  if(!unlock||!Table||!Table->ConIn||!Table->ConIn->ReadKeyStroke)return EFI_UNSUPPORTED;
  *unlock=FALSE;
#ifdef GU_ASUS_RELEASE_CANARY
  GuBootSay(L"\r\nASUS RTX 4090 RELEASE CANARY - NO GPU WRITES.\r\nU: one display-release attempt, then Windows. S/Esc or 30 s: stock Windows.\r\nThe display will go black while firmware releases the GPU. If Windows does not\r\nreturn within 4 minutes, power off fully and use Windows Boot Manager.\r\nLog: USB AD102-ASUS/RUNxxxx.TXT. No automatic retry.\r\n");
#else
  GuBootUnlockPrompt();
#endif
#ifdef GU_ASUS_RELEASE_CANARY
  for(UINTN i=0;i<300;i++) {
    EFI_INPUT_KEY key;EFI_STATUS s=Table->ConIn->ReadKeyStroke(Table->ConIn,&key);
    if(s==EFI_SUCCESS) {
      if(key.UnicodeChar=='u'||key.UnicodeChar=='U'){*unlock=TRUE;return EFI_SUCCESS;}
      if(key.ScanCode==0x17||key.UnicodeChar==27||key.UnicodeChar=='s'||key.UnicodeChar=='S')return EFI_SUCCESS;
    } else if(s!=EFI_NOT_READY)return s;
    s=Table->BootServices->Stall(100000);if(s!=EFI_SUCCESS)return s;
  }
  return EFI_SUCCESS;
#else
  for(;;) {
    EFI_INPUT_KEY key;EFI_STATUS s=Table->ConIn->ReadKeyStroke(Table->ConIn,&key);
    if(s==EFI_SUCCESS) {
      if(key.UnicodeChar=='u'||key.UnicodeChar=='U') {
        *unlock=TRUE;GuLog("Operator choice: U unlock\n");
        if(Table->ConOut&&Table->ConOut->SetAttribute)(VOID)Table->ConOut->SetAttribute(Table->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
        return EFI_SUCCESS;
      }
      if(key.UnicodeChar=='\r') {
        GuLog("Operator choice: Enter stock Windows\n");
        GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTGREEN,EFI_BLACK),L"\r\nStarting stock Windows without unlock...\r\n");
        if(Table->ConOut&&Table->ConOut->SetAttribute)(VOID)Table->ConOut->SetAttribute(Table->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
        return EFI_SUCCESS;
      }
      if(key.UnicodeChar=='m'||key.UnicodeChar=='M') {
        if(StageMemtest()==EFI_SUCCESS) {
          if(Table->ConOut&&Table->ConOut->SetAttribute)(VOID)Table->ConOut->SetAttribute(Table->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
          return EFI_SUCCESS;
        }
        GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTRED,EFI_BLACK),L"\r\n    Memory test is unavailable on this stick. Choose U or ENTER.\r\n");
      }
    } else if(s!=EFI_NOT_READY)return s;
    s=Table->BootServices->Stall(100000);if(s!=EFI_SUCCESS)return s;
  }
#endif
}
#ifndef GU_ASUS_RELEASE_CANARY
BOOLEAN GuBootMemtestChosen(VOID){return Memtest!=NULL;}
/* Call after GuBootClose. Memtest86+ does not normally return. */
EFI_STATUS GuBootMemtest(VOID) {
  if(!Memtest)return EFI_NOT_READY;
  return Table->BootServices->StartImage(Memtest,NULL,NULL);
}
/* Refused before any GPU change: keep the reason on screen until a key is pressed.
 * Returns TRUE when the operator chose the memory test and it is staged. */
BOOLEAN GuBootRefused(const char *stage,EFI_STATUS status) {
  if(Silent||!Table||!Table->ConIn||!Table->ConIn->ReadKeyStroke||!Table->BootServices->Stall)return FALSE;
  CHAR16 text[96];UINTN at=0;
  for(const char *p=stage;p&&*p&&at<64;p++)text[at++]=(CHAR16)(UINT8)*p;
  text[at]=0;
  GuBootColor(EFI_TEXT_ATTR(EFI_YELLOW,EFI_BLACK),L"\r\n    Stopped at: ");GuBootSay(text);
  for(at=0;at<16;at++)text[at]=L"0123456789abcdef"[(status>>(60-4*at))&15];
  text[at]=0;
  GuBootSay(L"   status 0x");GuBootSay(text);
  GuBootColor(EFI_TEXT_ATTR(EFI_WHITE,EFI_BLACK),
    L"\r\n\r\n    [ M ]        Memory test (Memtest86+)\r\n"
    L"    [ any key ]  Return to firmware setup\r\n");
  if(Table->ConIn->Reset)(VOID)Table->ConIn->Reset(Table->ConIn,FALSE);
  BOOLEAN chosen=FALSE;
  for(;;) {
    EFI_INPUT_KEY key;EFI_STATUS s=Table->ConIn->ReadKeyStroke(Table->ConIn,&key);
    if(s==EFI_SUCCESS) {
      if(key.UnicodeChar!='m'&&key.UnicodeChar!='M')break;
      if(StageMemtest()==EFI_SUCCESS){chosen=TRUE;break;}
      GuBootColor(EFI_TEXT_ATTR(EFI_LIGHTRED,EFI_BLACK),L"\r\n    Memory test is unavailable on this stick. Press any other key.\r\n");
    } else if(s!=EFI_NOT_READY)break;
    if(Table->BootServices->Stall(100000)!=EFI_SUCCESS)break;
  }
  if(Table->ConOut&&Table->ConOut->SetAttribute)(VOID)Table->ConOut->SetAttribute(Table->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
  return chosen;
}
#endif
EFI_STATUS GuBootClose(VOID) {
  EFI_STATUS s=EFI_SUCCESS;
  if(Log){s=Log->Flush(Log);EFI_STATUS closed=Log->Close(Log);Log=NULL;if(s==EFI_SUCCESS)s=closed;}
  if(Root){EFI_STATUS closed=Root->Close(Root);Root=NULL;if(s==EFI_SUCCESS)s=closed;}
  return s;
}
EFI_STATUS GuBootWindows(VOID) {
  if(!Windows)return EFI_NOT_READY;
  return Table->BootServices->StartImage(Windows,NULL,NULL);
}
VOID GuBootHalt(VOID) {
  GuBootSay(L"\r\nSTOPPED. Power OFF fully; next boot use Windows Boot Manager.\r\n");
  for(;;)__asm__ volatile("pause");
}
