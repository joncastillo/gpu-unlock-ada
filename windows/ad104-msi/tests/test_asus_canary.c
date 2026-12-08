/* SPDX-License-Identifier: GPL-2.0-only */
/* Replay the captured ASUS aggregate release; all EFI effects are simulated. */
#include "../asus_release.c"
#include "../format.h"
#include "../build/asus-fixture/asus_capture_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

enum MODE {OK,WRONG_DRIVER,EXTRA_OWNER,STOP1_FAIL,STOP2_FAIL,STOP3_FAIL,
  CLAIM_FAIL,ATTR_FAIL,CLOSE_FAIL,COLD_CHANGED,BAD_SIBLING_PATH,MODE_COUNT};
static enum MODE Mode;static unsigned Checks;
#define CHECK(x) do{Checks++;if(!(x)){fprintf(stderr,"ASUS canary FAIL mode=%u line=%u: %s\n",Mode,__LINE__,#x);exit(1);}}while(0)
GU_PLATFORM Gu;
static EFI_BOOT_SERVICES Bs;static EFI_SYSTEM_TABLE St;static EFI_PCI_IO_PROTOCOL Io;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL Keys;static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL Text;
static EFI_GRAPHICS_OUTPUT_PROTOCOL PhysicalGop,AggregateGop;
static EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE PhysicalMode,AggregateMode;
static EFI_GRAPHICS_OUTPUT_MODE_INFORMATION PhysicalInfo;
static EFI_DRIVER_BINDING_PROTOCOL Bind[5];static EFI_LOADED_IMAGE_PROTOCOL Images[5];
static UINT8 *Code[5];static UINT32 Config[64];static UINT64 AttributesValue;
static UINTN Stage,Stops,Enables,Closes;static BOOLEAN Exclusive,Cold;
static EFI_GUID DummyGuid={0x12345678,0x1234,0x5678,{1,2,3,4,5,6,7,8}};
static char Notes[65536];static size_t NotesUsed;

static EFI_HANDLE H(UINTN id){return (EFI_HANDLE)(id+1);}
static EFI_HANDLE RoleAgent(UINTN role){
  static const UINTN ids[]={FX_OUT_AGENT,FX_GFX_AGENT,FX_NV_AGENT,FX_EDID_AGENT,FX_COMBO_AGENT};
  return H(ids[role]);
}
static EFI_HANDLE RoleImage(UINTN role){
  static const UINTN ids[]={FX_OUT_IMAGE,FX_GFX_IMAGE,FX_NV_IMAGE,FX_EDID_IMAGE,FX_COMBO_IMAGE};
  return H(ids[role]);
}
static const UINT8 *FixturePath(UINTN id) {
  for(UINTN i=0;i<sizeof(FxPaths)/sizeof(FxPaths[0]);i++)
    if(FxPaths[i].handle==id)return FxPathBytes+FxPaths[i].offset;
  return NULL;
}
static BOOLEAN Filter(const FX_EDGE *e) {
  if(Stage>=1&&e->handle==FX_PRIMARY&&e->agent==FX_EDID_AGENT&&Guid(&e->protocol,&EdidGuid))return TRUE;
  if(Stage>=2&&e->handle==FX_SIBLING&&e->agent==FX_EDID_AGENT&&Guid(&e->protocol,&EdidGuid))return TRUE;
  if(Stage>=3&&(e->handle==FX_PRIMARY||e->handle==FX_SIBLING||e->handle==FX_AGG))return TRUE;
  if(Stage>=3&&e->handle==FX_PCI&&e->agent==FX_NV_AGENT)return TRUE;
  if(Stage>=3&&e->agent==FX_COMBO_AGENT&&e->handle!=FX_PCI)return TRUE;
  return FALSE;
}
static EFI_STATUS EFIAPI KeyRead(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *p,EFI_INPUT_KEY *key){(void)p;(void)key;return EFI_NOT_READY;}
static EFI_STATUS EFIAPI KeyReset(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *p,BOOLEAN verify){(void)p;(void)verify;return EFI_SUCCESS;}
VOID GuLog(const char *format,...){
  char line[2048];va_list args;va_start(args,format);size_t n=GuFormatV(line,sizeof(line),format,args);va_end(args);
  CHECK(n!=(size_t)-1&&n<sizeof(line)&&NotesUsed+n<sizeof(Notes));memcpy(Notes+NotesUsed,line,n);NotesUsed+=n;Notes[NotesUsed]=0;
}
VOID GuLogText(const char *text){(void)text;}
BOOLEAN GuBootLogOpen(VOID){return TRUE;}
BOOLEAN GuTargetConfig(const UINT32 *c,UINTN s,UINTN b,UINTN d,UINTN f){return c[0]==GU_BOARD_ID&&c[11]==GU_BOARD_SUBSYSTEM&&!s&&b==1&&!d&&!f;}
BOOLEAN GuAd104ColdEntry(VOID){return Cold;}
BOOLEAN GuSafeToReturn(VOID){return TRUE;}
UINT32 GuRead32(UINT32 offset){
#ifdef GU_ASUS_RELEASE_CANARY
  (void)offset;return 0;
#else
  switch(offset){case 0:return 0x192000a1;case 0x110100:return 0x10;case 0x1fa828:return 0;
    case 0x82381c:return 0x88888888;case 0x823820:return 8;case 0x823818:return 0;
    case 0x823804:return 0xffffffff;default:return 0;}
#endif
}
static EFI_STATUS EFIAPI Free(VOID *p){free(p);return EFI_SUCCESS;}
static EFI_STATUS EFIAPI Locate(EFI_LOCATE_SEARCH_TYPE kind,EFI_GUID *guid,VOID *key,UINTN *count,EFI_HANDLE **out) {
  (void)key;*out=NULL;
  if(kind==AllHandles){*count=FX_HANDLE_COUNT;*out=malloc(*count*sizeof(**out));CHECK(*out);for(UINTN i=0;i<*count;i++)(*out)[i]=H(i);return EFI_SUCCESS;}
  CHECK(kind==ByProtocol&&Guid(guid,&GopGuid));
  *count=Stage>=3?1:2;*out=malloc(*count*sizeof(**out));CHECK(*out);
  (*out)[0]=H(Stage>=3?FX_AGG:FX_PRIMARY);if(Stage<3)(*out)[1]=H(FX_AGG);return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Handle(EFI_HANDLE handle,EFI_GUID *guid,VOID **out) {
  *out=NULL;UINTN id=(UINTN)handle-1;
  if(Guid(guid,&PathGuid)){
    const UINT8 *path=FixturePath(id);
    if(Mode==BAD_SIBLING_PATH&&id==FX_SIBLING)path=FixturePath(FX_PRIMARY);
    if(path)*out=(VOID *)path;
  }
  if(Guid(guid,&PciGuid)&&id==FX_PCI)*out=&Io;
  if(Guid(guid,&GopGuid)&&id==FX_PRIMARY&&Stage<3)*out=&PhysicalGop;
  if(Guid(guid,&GopGuid)&&id==FX_AGG)*out=&AggregateGop;
  if(Guid(guid,&InputGuid)&&id==FX_CONSOLE)*out=&Keys;
  if(Guid(guid,&TextGuid)&&id==FX_CONSOLE)*out=&Text;
  for(UINTN i=0;i<5;i++) {
    if(Guid(guid,&BindingGuid)&&handle==RoleAgent(i))*out=&Bind[i];
    if(Guid(guid,&ImageGuid)&&handle==RoleImage(i))*out=&Images[i];
  }
  return *out?EFI_SUCCESS:EFI_UNSUPPORTED;
}
static EFI_STATUS EFIAPI Protocols(EFI_HANDLE handle,EFI_GUID ***out,UINTN *count) {
  EFI_GUID *unique[64];*count=0;UINTN id=(UINTN)handle-1;
  for(UINTN i=0;i<FX_EDGE_COUNT;i++)if(FxEdges[i].handle==id&&!Filter(&FxEdges[i])) {
    BOOLEAN seen=FALSE;for(UINTN j=0;j<*count;j++)if(Guid(unique[j],&FxEdges[i].protocol))seen=TRUE;
    if(!seen)unique[(*count)++]=(EFI_GUID *)&FxEdges[i].protocol;
  }
  if(id==FX_PCI){BOOLEAN seen=FALSE;for(UINTN j=0;j<*count;j++)if(Guid(unique[j],&PciGuid))seen=TRUE;if(!seen)unique[(*count)++]=&PciGuid;}
  if(!*count)unique[(*count)++]=&DummyGuid;
  *out=malloc(*count*sizeof(**out));CHECK(*out);memcpy(*out,unique,*count*sizeof(**out));return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Opens(EFI_HANDLE handle,EFI_GUID *guid,EFI_OPEN_PROTOCOL_INFORMATION_ENTRY **out,UINTN *count) {
  *out=calloc(160,sizeof(**out));CHECK(*out);*count=0;UINTN id=(UINTN)handle-1;
  for(UINTN i=0;i<FX_EDGE_COUNT;i++) {
    const FX_EDGE *e=&FxEdges[i];if(e->handle!=id||!Guid(guid,&e->protocol)||Filter(e))continue;
    (*out)[(*count)++]=(EFI_OPEN_PROTOCOL_INFORMATION_ENTRY){H(e->agent),H(e->controller),e->attributes,e->count};
  }
  if(Exclusive&&id==FX_PCI&&Guid(guid,&PciGuid))(*out)[(*count)++]=(EFI_OPEN_PROTOCOL_INFORMATION_ENTRY){H(FX_HANDLE_COUNT+1),NULL,EFI_OPEN_PROTOCOL_EXCLUSIVE,1};
  if(Mode==EXTRA_OWNER&&id==FX_PCI&&Guid(guid,&PciGuid))(*out)[(*count)++]=(EFI_OPEN_PROTOCOL_INFORMATION_ENTRY){H(FX_HANDLE_COUNT+2),H(FX_PCI),EFI_OPEN_PROTOCOL_BY_DRIVER,1};
  return EFI_SUCCESS;
}
static EFI_TPL EFIAPI Raise(EFI_TPL tpl){CHECK(tpl==TPL_NOTIFY);return TPL_APPLICATION;}
static VOID EFIAPI Restore(EFI_TPL tpl){CHECK(tpl==TPL_APPLICATION);}
static EFI_STATUS EFIAPI Location(EFI_PCI_IO_PROTOCOL *p,UINTN *s,UINTN *b,UINTN *d,UINTN *f){CHECK(p==&Io);*s=*d=*f=0;*b=1;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI ConfigRead(EFI_PCI_IO_PROTOCOL *p,EFI_PCI_IO_PROTOCOL_WIDTH w,UINT32 off,UINTN count,VOID *out){CHECK(p==&Io&&w==EfiPciIoWidthUint32&&!off&&count==64);memcpy(out,Config,sizeof(Config));return EFI_SUCCESS;}
static EFI_STATUS EFIAPI GetBar(EFI_PCI_IO_PROTOCOL *p,UINT8 index,UINT64 *support,VOID **out){
  CHECK(p==&Io&&!index);*support=0;EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR *d=calloc(1,sizeof(*d));CHECK(d);
  d->Desc=0x8a;d->Len=43;d->AddrRangeMin=GU_BAR0_BASE;d->AddrRangeMax=GU_BAR0_BASE+0xffffff;d->AddrLen=0x1000000;*out=d;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Attributes(EFI_PCI_IO_PROTOCOL *p,EFI_PCI_IO_PROTOCOL_ATTRIBUTE_OPERATION op,UINT64 mask,UINT64 *out){
  CHECK(p==&Io);
  if(op==EfiPciIoAttributeOperationGet){CHECK(out&&!mask);*out=AttributesValue;return EFI_SUCCESS;}
  if(op==EfiPciIoAttributeOperationSupported){CHECK(out&&!mask);*out=EFI_PCI_IO_ATTRIBUTE_IO|EFI_PCI_IO_ATTRIBUTE_MEMORY;return EFI_SUCCESS;}
  CHECK(op==EfiPciIoAttributeOperationEnable&&mask==(EFI_PCI_IO_ATTRIBUTE_IO|EFI_PCI_IO_ATTRIBUTE_MEMORY)&&!out&&Exclusive);
  Enables++;if(Mode==ATTR_FAIL)return EFI_DEVICE_ERROR;AttributesValue|=mask;Config[1]|=3;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Open(EFI_HANDLE h,EFI_GUID *g,VOID **out,EFI_HANDLE agent,EFI_HANDLE controller,UINT32 attrs){
  CHECK(h==H(FX_PCI)&&Guid(g,&PciGuid)&&agent==H(FX_HANDLE_COUNT+1)&&!controller&&attrs==EFI_OPEN_PROTOCOL_EXCLUSIVE&&Stage==3&&!Exclusive);
  if(Mode==CLAIM_FAIL)return EFI_ACCESS_DENIED;Exclusive=TRUE;*out=&Io;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Close(EFI_HANDLE h,EFI_GUID *g,EFI_HANDLE agent,EFI_HANDLE controller){
  CHECK(h==H(FX_PCI)&&Guid(g,&PciGuid)&&agent==H(FX_HANDLE_COUNT+1)&&!controller&&Exclusive);Closes++;
  if(Mode==CLOSE_FAIL)return EFI_DEVICE_ERROR;Exclusive=FALSE;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Disconnect(EFI_HANDLE controller,EFI_HANDLE driver,EFI_HANDLE child){
  CHECK(!child&&Stops<3);
  EFI_HANDLE expected_controller=Stops==0?H(FX_PRIMARY):Stops==1?H(FX_SIBLING):H(FX_PCI);
  EFI_HANDLE expected_driver=Stops<2?H(FX_EDID_AGENT):H(FX_NV_AGENT);
  CHECK(controller==expected_controller&&driver==expected_driver);Stops++;Stage=Stops;
  if(Stage==3){Config[1]&=~3u;AttributesValue=0;}
  if(Mode==COLD_CHANGED&&Stage==1)Cold=FALSE;
  if((Mode==STOP1_FAIL&&Stage==1)||(Mode==STOP2_FAIL&&Stage==2)||(Mode==STOP3_FAIL&&Stage==3))return EFI_DEVICE_ERROR;
  return EFI_SUCCESS;
}
static void LoadCode(const char *directory) {
  static const char *names[]={"out-code.bin","gfx-code.bin","nv-code.bin","edid-code.bin","combo-code.bin"};
  static const UINTN sizes[]={0x6ae0,0x3bc0,0x278e0,0x9000,0x2180};
  static const UINTN rvas[]={0x2a0,0x2a0,0x280,0x1000,0x2a0};
  for(UINTN i=0;i<5;i++) {
    char path[4096];CHECK(snprintf(path,sizeof(path),"%s/%s",directory,names[i])>0);
    FILE *file=fopen(path,"rb");CHECK(file);Code[i]=calloc(1,sizes[i]);CHECK(Code[i]);
    CHECK(fread(Code[i]+rvas[i],1,sizes[i]-rvas[i],file)>0&&fgetc(file)==EOF);fclose(file);
  }
}
static void Setup(void) {
  memset(&Gu,0,sizeof(Gu));memset(&Plan,0,sizeof(Plan));memset(&Bs,0,sizeof(Bs));memset(&St,0,sizeof(St));memset(&Io,0,sizeof(Io));
  memset(&Keys,0,sizeof(Keys));memcpy(Config,FxConfig,sizeof(Config));Stage=Stops=Enables=Closes=0;Exclusive=FALSE;Cold=TRUE;NotesUsed=0;Notes[0]=0;
  Bs.LocateHandleBuffer=Locate;Bs.HandleProtocol=Handle;Bs.ProtocolsPerHandle=Protocols;Bs.OpenProtocolInformation=Opens;Bs.FreePool=Free;
  Bs.RaiseTPL=Raise;Bs.RestoreTPL=Restore;Bs.OpenProtocol=Open;Bs.CloseProtocol=Close;Bs.DisconnectController=Disconnect;
  St.BootServices=&Bs;St.ConsoleInHandle=St.ConsoleOutHandle=St.StandardErrorHandle=H(FX_CONSOLE);St.ConIn=&Keys;St.ConOut=St.StdErr=&Text;
  Keys.ReadKeyStroke=KeyRead;Keys.Reset=KeyReset;Keys.WaitForKey=(EFI_EVENT)1;
  PhysicalGop.Mode=&PhysicalMode;PhysicalMode.Info=&PhysicalInfo;PhysicalMode.SizeOfInfo=sizeof(PhysicalInfo);
  PhysicalMode.FrameBufferBase=0x4000000000ULL;PhysicalMode.FrameBufferSize=0x870000;
  AggregateGop.Mode=&AggregateMode;AggregateMode.FrameBufferBase=0;AggregateMode.FrameBufferSize=0;
  Io.Pci.Read=ConfigRead;Io.GetLocation=Location;Io.GetBarAttributes=GetBar;Io.Attributes=Attributes;
  AttributesValue=EFI_PCI_IO_ATTRIBUTE_IO|EFI_PCI_IO_ATTRIBUTE_MEMORY;
  Gu.bs=&Bs;Gu.pci=&Io;Gu.image=H(FX_HANDLE_COUNT+1);Gu.handle=H(FX_PCI);Gu.profile_verified=Gu.prom_verified=TRUE;
  static const UINTN sizes[]={0x6ae0,0x3bc0,0x278e0,0x9000,0x2180};
  static const UINTN stops[]={0x104c,0xb2c,0x6ec,0x14d4,0x88c};
  static const UINT32 versions[]={0x10,0x10,0x7000b,1,0x11};
  const UINT8 *files[]={OutFile,GfxFile,NvFile,EdidFile,ComboFile};
  for(UINTN i=0;i<5;i++) {
    memset(&Bind[i],0,sizeof(Bind[i]));memset(&Images[i],0,sizeof(Images[i]));
    Bind[i].DriverBindingHandle=RoleAgent(i);Bind[i].ImageHandle=RoleImage(i);Bind[i].Version=versions[i];
    Bind[i].Stop=(EFI_DRIVER_BINDING_STOP)(UINTN)(Code[i]+stops[i]);
    Images[i].ImageBase=Code[i];Images[i].ImageSize=sizes[i];Images[i].ImageCodeType=i==3?EfiRuntimeServicesCode:EfiBootServicesCode;
    Images[i].DeviceHandle=i==2?H(FX_PCI):H(8);Images[i].FilePath=(VOID *)files[i];
  }
  if(Mode==WRONG_DRIVER)Bind[4].Version++;
}
static void PrepareFinishState(void) {
#ifndef GU_ASUS_RELEASE_CANARY
  Gu.quiesced=TRUE;Gu.flrs=1;
#endif
}
int main(int argc,char **argv) {
  CHECK(argc==2);LoadCode(argv[1]);
  for(Mode=OK;Mode<MODE_COUNT;Mode++) {
    Setup();EFI_STATUS status=GuMsiPreflight(&St,Gu.image,Gu.handle);
    if(Mode==WRONG_DRIVER||Mode==EXTRA_OWNER||Mode==BAD_SIBLING_PATH){CHECK(status!=EFI_SUCCESS&&!Stops&&!GuMsiMutated());continue;}
    CHECK(status==EFI_SUCCESS);status=GuMsiRelease();
    if(Mode==OK||Mode==CLOSE_FAIL) {
      CHECK(status==EFI_SUCCESS&&Stops==3&&Enables==1&&Exclusive&&Gu.owned&&GuMsiReleased());
      PrepareFinishState();
      status=GuMsiFinish();
      if(Mode==OK){CHECK(status==EFI_SUCCESS&&!Exclusive&&!Gu.owned&&Closes==1&&GuMsiReadyForWindows());}
      else CHECK(status!=EFI_SUCCESS&&Exclusive&&Closes==1&&!GuMsiReadyForWindows());
    } else {
      CHECK(status!=EFI_SUCCESS&&GuMsiMutated()&&Stops<=3);
      if(Mode==CLAIM_FAIL||Mode==ATTR_FAIL)CHECK(Stage==3);
      CHECK(!GuMsiReadyForWindows());
    }
    printf("ASUS canary case %u PASS stops=%zu decode_writes=%zu\n",Mode,(size_t)Stops,(size_t)Enables);
  }
  for(UINTN i=0;i<5;i++)free(Code[i]);
  printf("ASUS canary: %u checks across %u cases; captured graph/code, all callbacks simulated.\n",Checks,MODE_COUNT);
  return 0;
}
