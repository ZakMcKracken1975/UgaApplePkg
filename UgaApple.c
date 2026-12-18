// TRANCHE 1 di 4 — Header, Strutture, Variabili Globali e Helper Rilevamento Binario Apple

#include "UgaApple.h"
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>

#define AMD_BRIDGE_SIGNATURE SIGNATURE_32('G', '2', 'U', 'B')

typedef struct {
  UINT32                       Signature;
  EFI_HANDLE                   GopHandle;
  EFI_HANDLE                   PciHandle;
  EFI_PCI_IO_PROTOCOL          *PciIo;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_UGA_DRAW_PROTOCOL        UgaDraw;
  APPLE_SCREEN_INFO_PROTOCOL   AppleScreenInfo;
  APPLE_GRAPH_CONFIG_PROTOCOL  AppleGraphConfig;
} AMD_GOP_BRIDGE_DATA;

#define BRIDGE_FROM_UGA(a) \
  ((AMD_GOP_BRIDGE_DATA *)((UINT8 *)(a) - OFFSET_OF(AMD_GOP_BRIDGE_DATA, UgaDraw)))

#define BRIDGE_FROM_APPLE_SCREEN(a) \
  ((AMD_GOP_BRIDGE_DATA *)((UINT8 *)(a) - OFFSET_OF(AMD_GOP_BRIDGE_DATA, AppleScreenInfo)))

#define BRIDGE_FROM_GRAPH_CONFIG(a) \
  ((AMD_GOP_BRIDGE_DATA *)((UINT8 *)(a) - OFFSET_OF(AMD_GOP_BRIDGE_DATA, AppleGraphConfig)))

STATIC EFI_GUID mAppleScreenInfoGuid  = APPLE_SCREEN_INFO_PROTOCOL_GUID;
STATIC EFI_GUID mAppleGraphConfigGuid = APPLE_GRAPH_CONFIG_PROTOCOL_GUID;
STATIC EFI_GUID mConsoleControlGuid   = EFI_CONSOLE_CONTROL_PROTOCOL_GUID;
STATIC EFI_GUID mConsoleOutDeviceGuid = EFI_CONSOLE_OUT_DEVICE_GUID;
STATIC EFI_GUID mDevicePropertiesGuid = EFI_DEVICE_PROPERTIES_PROTOCOL_GUID;

EFI_HANDLE        gAmdImageHandle = NULL;
EFI_SYSTEM_TABLE  *gAmdST         = NULL;
EFI_BOOT_SERVICES *gAmdBS         = NULL;

STATIC EFI_CONSOLE_CONTROL_PROTOCOL_GET_MODE mOrigConsoleGetMode    = NULL;
STATIC EFI_CONSOLE_CONTROL_PROTOCOL_SET_MODE mOrigConsoleSetMode    = NULL;
STATIC EFI_CONSOLE_CONTROL_SCREEN_MODE       mCurrentConsoleMode    = EfiConsoleControlScreenGraphics;
STATIC AMD_GOP_BRIDGE_DATA                   *mPrimaryBridge        = NULL;
STATIC EFI_IMAGE_START                       mOrigStartImage        = NULL;
STATIC EFI_TEXT_CLEAR_SCREEN                 mOrigConOutClearScreen = NULL;

STATIC
VOID
ClearPrimaryScreenColor (
  IN UINT8 Red,
  IN UINT8 Green,
  IN UINT8 Blue
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Color;

  if (mPrimaryBridge == NULL || mPrimaryBridge->Gop == NULL ||
      mPrimaryBridge->Gop->Mode == NULL || mPrimaryBridge->Gop->Mode->Info == NULL ||
      mPrimaryBridge->Gop->Blt == NULL) {
    return;
  }

  Color.Red      = Red;
  Color.Green    = Green;
  Color.Blue     = Blue;
  Color.Reserved = 0;

  mPrimaryBridge->Gop->Blt(
                         mPrimaryBridge->Gop,
                         &Color,
                         EfiBltVideoFill,
                         0,
                         0,
                         0,
                         0,
                         mPrimaryBridge->Gop->Mode->Info->HorizontalResolution,
                         mPrimaryBridge->Gop->Mode->Info->VerticalResolution,
                         0
                         );
}

STATIC
VOID
ClearPrimaryScreen (
  VOID
  )
{
  ClearPrimaryScreenColor(0xBF, 0xBF, 0xBF);
}

STATIC
BOOLEAN
ContainsCaseInsensitive16 (
  IN CONST CHAR16 *Haystack,
  IN CONST CHAR16 *Needle
  )
{
  UINTN i;
  UINTN j;

  if (Haystack == NULL || Needle == NULL || Needle[0] == L'\0') {
    return FALSE;
  }

  for (i = 0; Haystack[i] != L'\0'; i++) {
    for (j = 0; Needle[j] != L'\0'; j++) {
      CHAR16 c1 = Haystack[i + j];
      CHAR16 c2 = Needle[j];
      if (c1 == L'\0') {
        return FALSE;
      }
      if (c1 >= L'A' && c1 <= L'Z') c1 = (CHAR16)(c1 + 32);
      if (c2 >= L'A' && c2 <= L'Z') c2 = (CHAR16)(c2 + 32);
      if (c1 != c2) {
        break;
      }
    }
    if (Needle[j] == L'\0') {
      return TRUE;
    }
  }
  return FALSE;
}

STATIC
BOOLEAN
IsAppleBootBinary (
  IN EFI_HANDLE ImageHandle
  )
{
  EFI_STATUS                Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL  *Node;

  if (ImageHandle == NULL) {
    return TRUE;
  }

  Status = gAmdBS->HandleProtocol(
                     ImageHandle,
                     &gEfiLoadedImageProtocolGuid,
                     (VOID **)&LoadedImage
                     );
  if (EFI_ERROR(Status) || LoadedImage == NULL || LoadedImage->FilePath == NULL) {
    return TRUE;
  }

  Node = LoadedImage->FilePath;
  while (!IsDevicePathEnd(Node)) {
    if (DevicePathType(Node) == MEDIA_DEVICE_PATH &&
        DevicePathSubType(Node) == MEDIA_FILEPATH_DP) {
      FILEPATH_DEVICE_PATH *Fp = (FILEPATH_DEVICE_PATH *)Node;
      if (ContainsCaseInsensitive16(Fp->PathName, L"boot.efi") ||
          ContainsCaseInsensitive16(Fp->PathName, L"bootpicker") ||
          ContainsCaseInsensitive16(Fp->PathName, L"coreservices") ||
          ContainsCaseInsensitive16(Fp->PathName, L"apple")) {
        return TRUE;
      }
      if (ContainsCaseInsensitive16(Fp->PathName, L"shell") ||
          ContainsCaseInsensitive16(Fp->PathName, L"bootx64.efi")) {
        return FALSE;
      }
    }
    Node = NextDevicePathNode(Node);
  }

  return TRUE;
}


// TRANCHE 2 di 4 — Hook ConsoleControl, StartImage e Device Properties

EFI_STATUS
EFIAPI
HookConsoleControlGetMode (
  IN  EFI_CONSOLE_CONTROL_PROTOCOL    *This,
  OUT EFI_CONSOLE_CONTROL_SCREEN_MODE *Mode,
  OUT BOOLEAN                         *GopUgaExists OPTIONAL,
  OUT BOOLEAN                         *StdInLocked  OPTIONAL
  )
{
  if (Mode != NULL) {
    *Mode = mCurrentConsoleMode;
  }
  if (GopUgaExists != NULL) {
    *GopUgaExists = TRUE;
  }
  if (StdInLocked != NULL) {
    *StdInLocked = FALSE;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
HookStartImage (
  IN  EFI_HANDLE ImageHandle,
  OUT UINTN      *ExitDataSize,
  OUT CHAR16     **ExitData OPTIONAL
  )
{
  EFI_CONSOLE_CONTROL_PROTOCOL    *ConsoleControl = NULL;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *DirectTxtOut   = NULL;

  if (IsAppleBootBinary(ImageHandle)) {
    mCurrentConsoleMode = EfiConsoleControlScreenGraphics;
    ClearPrimaryScreen();
  } else {
    mCurrentConsoleMode = EfiConsoleControlScreenText;

    if (!EFI_ERROR(gAmdBS->LocateProtocol(&mConsoleControlGuid, NULL, (VOID **)&ConsoleControl)) &&
        ConsoleControl != NULL && ConsoleControl->SetMode != NULL) {
      ConsoleControl->SetMode(ConsoleControl, EfiConsoleControlScreenText);
    }

    ClearPrimaryScreenColor(0x00, 0x00, 0x00);

    if (mPrimaryBridge != NULL && mPrimaryBridge->GopHandle != NULL &&
        !EFI_ERROR(gAmdBS->HandleProtocol(mPrimaryBridge->GopHandle, &gEfiSimpleTextOutProtocolGuid, (VOID **)&DirectTxtOut)) &&
        DirectTxtOut != NULL && gAmdST != NULL) {
      gAmdST->ConOut = DirectTxtOut;
      gAmdST->StdErr = DirectTxtOut;
    }

    if (gAmdST != NULL && gAmdST->ConOut != NULL) {
      if (gAmdST->ConOut->Reset != NULL) {
        gAmdST->ConOut->Reset(gAmdST->ConOut, FALSE);
      }
      if (gAmdST->ConOut->SetMode != NULL && gAmdST->ConOut->Mode != NULL && gAmdST->ConOut->Mode->MaxMode > 0) {
        gAmdST->ConOut->SetMode(gAmdST->ConOut, gAmdST->ConOut->Mode->MaxMode - 1);
      }
      if (gAmdST->ConOut->EnableCursor != NULL) {
        gAmdST->ConOut->EnableCursor(gAmdST->ConOut, TRUE);
      }
    }
  }

  if (mOrigStartImage != NULL) {
    return mOrigStartImage(ImageHandle, ExitDataSize, ExitData);
  }
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
HookConsoleControlSetMode (
  IN EFI_CONSOLE_CONTROL_PROTOCOL    *This,
  IN EFI_CONSOLE_CONTROL_SCREEN_MODE Mode
  )
{
  mCurrentConsoleMode = Mode;

  if (Mode == EfiConsoleControlScreenText) {
    if (mOrigConsoleSetMode != NULL) {
      mOrigConsoleSetMode(This, EfiConsoleControlScreenGraphics);
      mOrigConsoleSetMode(This, EfiConsoleControlScreenText);
    }
    ClearPrimaryScreenColor(0x00, 0x00, 0x00);
    return EFI_SUCCESS;
  }

  if (mOrigConsoleSetMode != NULL) {
    mOrigConsoleSetMode(This, Mode);
  }
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
HookConOutClearScreen (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This
  )
{
  EFI_STATUS Status = EFI_SUCCESS;

  if (mOrigConOutClearScreen != NULL) {
    Status = mOrigConOutClearScreen(This);
  }

  if (mCurrentConsoleMode == EfiConsoleControlScreenGraphics) {
    ClearPrimaryScreen();
  }
  return Status;
}

STATIC
VOID
InjectAppleDeviceProperties (
  IN EFI_HANDLE          PciHandle,
  IN EFI_HANDLE          GopHandle,
  IN EFI_PCI_IO_PROTOCOL *PciIo
  )
{
  EFI_STATUS                     Status;
  EFI_DEVICE_PROPERTIES_PROTOCOL *DevProps;
  EFI_DEVICE_PATH_PROTOCOL       *PciDevPath;
  UINT32                         BootDisplayVal = 1;
  CHAR8                          DeviceType[]   = "display";
  CHAR8                          *ModelName     = "Uga on Gop Graphics";
  UINT16                         VendorId       = 0;

  Status = gAmdBS->LocateProtocol(&mDevicePropertiesGuid, NULL, (VOID **)&DevProps);
  if (EFI_ERROR(Status) || DevProps == NULL || DevProps->SetDeviceProperty == NULL) {
    return;
  }

  if (PciIo != NULL && PciIo->Pci.Read != NULL) {
    PciIo->Pci.Read(PciIo, EfiPciIoWidthUint16, 0x00, 1, &VendorId);

    switch (VendorId) {
      case 0x1002:
        ModelName = "AMD Uga Graphics";
        break;
      case 0x10DE:
        ModelName = "NVIDIA Uga Graphics";
        break;
      case 0x8086:
        ModelName = "Intel Uga Graphics";
        break;
      default:
        ModelName = "Uga on Gop Graphics";
        break;
    }
  }

  if (PciHandle != NULL &&
      !EFI_ERROR(gAmdBS->HandleProtocol(PciHandle, &gEfiDevicePathProtocolGuid, (VOID **)&PciDevPath)) &&
      PciDevPath != NULL) {
    DevProps->SetDeviceProperty(DevProps, PciDevPath, L"AAPL,boot-display", &BootDisplayVal, sizeof(BootDisplayVal));
    DevProps->SetDeviceProperty(DevProps, PciDevPath, L"device_type", DeviceType, sizeof(DeviceType));
    DevProps->SetDeviceProperty(DevProps, PciDevPath, L"model", ModelName, (UINT32)(AsciiStrLen(ModelName) + 1));
  }
}


// TRANCHE 3 di 4 — UgaDraw, AppleScreenInfo, AppleGraphConfig e Supported

EFI_STATUS
EFIAPI
BridgeUgaGetMode (
  IN  EFI_UGA_DRAW_PROTOCOL *This,
  OUT UINT32                *HorizontalResolution,
  OUT UINT32                *VerticalResolution,
  OUT UINT32                *ColorDepth,
  OUT UINT32                *RefreshRate
  )
{
  AMD_GOP_BRIDGE_DATA *Bridge;

  if (This == NULL || HorizontalResolution == NULL || VerticalResolution == NULL ||
      ColorDepth == NULL || RefreshRate == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Bridge = BRIDGE_FROM_UGA(This);
  if (Bridge->Gop == NULL || Bridge->Gop->Mode == NULL || Bridge->Gop->Mode->Info == NULL) {
    return EFI_NOT_STARTED;
  }

  *HorizontalResolution = Bridge->Gop->Mode->Info->HorizontalResolution;
  *VerticalResolution   = Bridge->Gop->Mode->Info->VerticalResolution;
  *ColorDepth           = 32;
  *RefreshRate          = 60;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
BridgeUgaSetMode (
  IN EFI_UGA_DRAW_PROTOCOL *This,
  IN UINT32                HorizontalResolution,
  IN UINT32                VerticalResolution,
  IN UINT32                ColorDepth,
  IN UINT32                RefreshRate
  )
{
  AMD_GOP_BRIDGE_DATA                  *Bridge;
  UINT32                               ModeIdx;
  UINTN                                InfoSize;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Bridge = BRIDGE_FROM_UGA(This);
  if (Bridge->Gop == NULL || Bridge->Gop->QueryMode == NULL || Bridge->Gop->SetMode == NULL) {
    return EFI_NOT_STARTED;
  }

  if (Bridge->Gop->Mode != NULL && Bridge->Gop->Mode->Info != NULL) {
    if (HorizontalResolution <= Bridge->Gop->Mode->Info->HorizontalResolution &&
        VerticalResolution <= Bridge->Gop->Mode->Info->VerticalResolution) {
      return EFI_SUCCESS;
    }
  }

  for (ModeIdx = 0; ModeIdx < Bridge->Gop->Mode->MaxMode; ModeIdx++) {
    if (!EFI_ERROR(Bridge->Gop->QueryMode(Bridge->Gop, ModeIdx, &InfoSize, &Info)) && Info != NULL) {
      if (Info->HorizontalResolution == HorizontalResolution &&
          Info->VerticalResolution == VerticalResolution) {
        gAmdBS->FreePool(Info);
        return Bridge->Gop->SetMode(Bridge->Gop, ModeIdx);
      }
      gAmdBS->FreePool(Info);
    }
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
BridgeUgaBlt (
  IN EFI_UGA_DRAW_PROTOCOL *This,
  IN EFI_UGA_PIXEL         *BltBuffer OPTIONAL,
  IN EFI_UGA_BLT_OPERATION BltOperation,
  IN UINTN                 SourceX,
  IN UINTN                 SourceY,
  IN UINTN                 DestinationX,
  IN UINTN                 DestinationY,
  IN UINTN                 Width,
  IN UINTN                 Height,
  IN UINTN                 Delta OPTIONAL
  )
{
  AMD_GOP_BRIDGE_DATA *Bridge;
  UINTN               ByteDelta;

  if (This == NULL || (UINT32)BltOperation >= EfiUgaBltMax) {
    return EFI_INVALID_PARAMETER;
  }

  Bridge = BRIDGE_FROM_UGA(This);
  if (Bridge->Gop == NULL) {
    return EFI_NOT_STARTED;
  }

  ByteDelta = Delta;
  if (ByteDelta != 0 &&
      (BltOperation == EfiUgaBltBufferToVideo || BltOperation == EfiUgaVideoToBltBuffer) &&
      ByteDelta < (Width * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL))) {
    ByteDelta = ByteDelta * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL);
  }

  return Bridge->Gop->Blt(
                        Bridge->Gop,
                        (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)BltBuffer,
                        (EFI_GRAPHICS_OUTPUT_BLT_OPERATION)BltOperation,
                        SourceX,
                        SourceY,
                        DestinationX,
                        DestinationY,
                        Width,
                        Height,
                        ByteDelta
                        );
}

EFI_STATUS
EFIAPI
BridgeAppleScreenGetInfo (
  IN  APPLE_SCREEN_INFO_PROTOCOL *This,
  OUT UINT64                     *BaseAddress,
  OUT UINT64                     *FrameBufferSize,
  OUT UINT32                     *BytesPerRow,
  OUT UINT32                     *Width,
  OUT UINT32                     *Height,
  OUT UINT32                     *Depth
  )
{
  AMD_GOP_BRIDGE_DATA *Bridge;
  UINT32              RowBytes;

  if (This == NULL || BaseAddress == NULL || FrameBufferSize == NULL ||
      BytesPerRow == NULL || Width == NULL || Height == NULL || Depth == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Bridge = BRIDGE_FROM_APPLE_SCREEN(This);
  if (Bridge->Gop == NULL || Bridge->Gop->Mode == NULL || Bridge->Gop->Mode->Info == NULL) {
    return EFI_NOT_STARTED;
  }

  RowBytes         = Bridge->Gop->Mode->Info->PixelsPerScanLine * 4;
  *BaseAddress     = Bridge->Gop->Mode->FrameBufferBase;
  *FrameBufferSize = (UINT64)RowBytes * (UINT64)Bridge->Gop->Mode->Info->VerticalResolution;
  *BytesPerRow     = RowBytes;
  *Width           = Bridge->Gop->Mode->Info->HorizontalResolution;
  *Height          = Bridge->Gop->Mode->Info->VerticalResolution;
  *Depth           = 32;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
BridgeGraphConfigRestoreConfig (
  IN APPLE_GRAPH_CONFIG_PROTOCOL *This,
  IN UINT32                      Unknown1,
  IN UINT32                      Unknown2,
  IN VOID                        *Unknown3,
  IN VOID                        *Unknown4
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
FindParentPciHandle (
  IN  EFI_HANDLE          GopHandle,
  OUT EFI_HANDLE          *OutPciHandle,
  OUT EFI_PCI_IO_PROTOCOL **OutPciIo
  )
{
  EFI_STATUS               Status;
  EFI_DEVICE_PATH_PROTOCOL *GopDevPath;
  EFI_DEVICE_PATH_PROTOCOL *TempPath;
  EFI_HANDLE               ParentHandle;

  Status = gAmdBS->HandleProtocol(GopHandle, &gEfiPciIoProtocolGuid, (VOID **)OutPciIo);
  if (!EFI_ERROR(Status) && *OutPciIo != NULL) {
    *OutPciHandle = GopHandle;
    return EFI_SUCCESS;
  }

  Status = gAmdBS->HandleProtocol(GopHandle, &gEfiDevicePathProtocolGuid, (VOID **)&GopDevPath);
  if (EFI_ERROR(Status) || GopDevPath == NULL) {
    return EFI_NOT_FOUND;
  }

  TempPath = GopDevPath;
  Status = gAmdBS->LocateDevicePath(&gEfiPciIoProtocolGuid, &TempPath, &ParentHandle);
  if (!EFI_ERROR(Status) && ParentHandle != NULL) {
    Status = gAmdBS->HandleProtocol(ParentHandle, &gEfiPciIoProtocolGuid, (VOID **)OutPciIo);
    if (!EFI_ERROR(Status) && *OutPciIo != NULL) {
      *OutPciHandle = ParentHandle;
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

EFI_STATUS
EFIAPI
BridgeDriverSupported (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  ControllerHandle,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath OPTIONAL
  )
{
  EFI_STATUS                   Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_UGA_DRAW_PROTOCOL        *ExistingUga;
  EFI_HANDLE                   PciHandle;
  EFI_PCI_IO_PROTOCOL          *PciIo;

  Status = gAmdBS->HandleProtocol(
                     ControllerHandle,
                     &gEfiUgaDrawProtocolGuid,
                     (VOID **)&ExistingUga
                     );
  if (!EFI_ERROR(Status) && ExistingUga != NULL) {
    return EFI_ALREADY_STARTED;
  }

  Status = gAmdBS->OpenProtocol(
                     ControllerHandle,
                     &gEfiGraphicsOutputProtocolGuid,
                     (VOID **)&Gop,
                     This->DriverBindingHandle,
                     ControllerHandle,
                     EFI_OPEN_PROTOCOL_GET_PROTOCOL
                     );
  if (EFI_ERROR(Status) || Gop == NULL || Gop->Mode == NULL) {
    return EFI_UNSUPPORTED;
  }

  Status = FindParentPciHandle(ControllerHandle, &PciHandle, &PciIo);
  if (EFI_ERROR(Status)) {
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}

// TRANCHE 4A di 4B — BridgeDriverStart, BridgeDriverStop e DriverBinding

EFI_STATUS
EFIAPI
BridgeDriverStart (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  ControllerHandle,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath OPTIONAL
  )
{
  EFI_STATUS                   Status;
  AMD_GOP_BRIDGE_DATA          *Bridge;
  EFI_UGA_DRAW_PROTOCOL        *ExistingUga;
  EFI_CONSOLE_CONTROL_PROTOCOL *ConsoleControl;
  VOID                         *ExistingProto;

  Status = gAmdBS->HandleProtocol(
                     ControllerHandle,
                     &gEfiUgaDrawProtocolGuid,
                     (VOID **)&ExistingUga
                     );
  if (!EFI_ERROR(Status) && ExistingUga != NULL) {
    return EFI_ALREADY_STARTED;
  }

  Status = gAmdBS->AllocatePool(EfiBootServicesData, sizeof(AMD_GOP_BRIDGE_DATA), (VOID **)&Bridge);
  if (EFI_ERROR(Status)) {
    return Status;
  }
  ZeroMem(Bridge, sizeof(AMD_GOP_BRIDGE_DATA));

  Bridge->Signature = AMD_BRIDGE_SIGNATURE;
  Bridge->GopHandle = ControllerHandle;

  Status = gAmdBS->OpenProtocol(
                     ControllerHandle,
                     &gEfiGraphicsOutputProtocolGuid,
                     (VOID **)&Bridge->Gop,
                     This->DriverBindingHandle,
                     ControllerHandle,
                     EFI_OPEN_PROTOCOL_GET_PROTOCOL
                     );
  if (EFI_ERROR(Status) || Bridge->Gop == NULL) {
    gAmdBS->FreePool(Bridge);
    return Status;
  }

  Status = FindParentPciHandle(ControllerHandle, &Bridge->PciHandle, &Bridge->PciIo);
  if (EFI_ERROR(Status)) {
    gAmdBS->CloseProtocol(
              ControllerHandle,
              &gEfiGraphicsOutputProtocolGuid,
              This->DriverBindingHandle,
              ControllerHandle
              );
    gAmdBS->FreePool(Bridge);
    return Status;
  }

  InjectAppleDeviceProperties(Bridge->PciHandle, ControllerHandle, Bridge->PciIo);

  if (Bridge->Gop->Mode != NULL && Bridge->Gop->QueryMode != NULL && Bridge->Gop->SetMode != NULL) {
    UINT32                               ModeIdx;
    UINT32                               UnpaddedMode     = 0;
    UINT64                               MaxUnpaddedPix   = 0;
    UINT32                               FallbackMode     = 0;
    UINT64                               MaxFallbackPix   = 0;
    UINTN                                InfoSize;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;

    for (ModeIdx = 0; ModeIdx < Bridge->Gop->Mode->MaxMode; ModeIdx++) {
      if (!EFI_ERROR(Bridge->Gop->QueryMode(Bridge->Gop, ModeIdx, &InfoSize, &Info)) && Info != NULL) {
        UINT64 Pixels = (UINT64)Info->HorizontalResolution * (UINT64)Info->VerticalResolution;

        if (Info->HorizontalResolution <= 2560) {
          if (Info->PixelsPerScanLine == Info->HorizontalResolution && Pixels > MaxUnpaddedPix) {
            MaxUnpaddedPix = Pixels;
            UnpaddedMode   = ModeIdx;
          }
          if (Pixels > MaxFallbackPix) {
            MaxFallbackPix = Pixels;
            FallbackMode   = ModeIdx;
          }
        }
        gAmdBS->FreePool(Info);
      }
    }

    Bridge->Gop->SetMode(Bridge->Gop, (MaxUnpaddedPix > 0) ? UnpaddedMode : FallbackMode);
  }

  gAmdBS->UninstallProtocolInterface(
            ControllerHandle,
            &gEfiGraphicsOutputProtocolGuid,
            Bridge->Gop
            );

  Bridge->UgaDraw.GetMode                = BridgeUgaGetMode;
  Bridge->UgaDraw.SetMode                = BridgeUgaSetMode;
  Bridge->UgaDraw.Blt                    = BridgeUgaBlt;
  Bridge->AppleScreenInfo.GetInfo        = BridgeAppleScreenGetInfo;
  Bridge->AppleGraphConfig.Version       = 1;
  Bridge->AppleGraphConfig.RestoreConfig = BridgeGraphConfigRestoreConfig;

  Status = gAmdBS->InstallMultipleProtocolInterfaces(
                     &ControllerHandle,
                     &gEfiUgaDrawProtocolGuid,
                     &Bridge->UgaDraw,
                     &mAppleScreenInfoGuid,
                     &Bridge->AppleScreenInfo,
                     &mAppleGraphConfigGuid,
                     &Bridge->AppleGraphConfig,
                     &mConsoleOutDeviceGuid,
                     NULL,
                     NULL
                     );
  if (EFI_ERROR(Status)) {
    gAmdBS->FreePool(Bridge);
    return Status;
  }

  if (mPrimaryBridge == NULL) {
    mPrimaryBridge = Bridge;
  }

  if (gAmdST != NULL && gAmdST->ConsoleOutHandle != NULL && gAmdST->ConsoleOutHandle != ControllerHandle) {
    EFI_UGA_DRAW_PROTOCOL *SplitterUga;

    if (!EFI_ERROR(gAmdBS->HandleProtocol(gAmdST->ConsoleOutHandle, &gEfiUgaDrawProtocolGuid, (VOID **)&SplitterUga))) {
      gAmdBS->ReinstallProtocolInterface(
                gAmdST->ConsoleOutHandle,
                &gEfiUgaDrawProtocolGuid,
                SplitterUga,
                &Bridge->UgaDraw
                );
    }

    ExistingProto = NULL;
    if (EFI_ERROR(gAmdBS->HandleProtocol(gAmdST->ConsoleOutHandle, &mAppleScreenInfoGuid, &ExistingProto))) {
      gAmdBS->InstallMultipleProtocolInterfaces(
                &gAmdST->ConsoleOutHandle,
                &mAppleScreenInfoGuid,
                &Bridge->AppleScreenInfo,
                NULL
                );
    }

    ExistingProto = NULL;
    if (EFI_ERROR(gAmdBS->HandleProtocol(gAmdST->ConsoleOutHandle, &mAppleGraphConfigGuid, &ExistingProto))) {
      gAmdBS->InstallMultipleProtocolInterfaces(
                &gAmdST->ConsoleOutHandle,
                &mAppleGraphConfigGuid,
                &Bridge->AppleGraphConfig,
                NULL
                );
    }
  }

  gAmdBS->ConnectController(ControllerHandle, NULL, NULL, TRUE);

  if (gAmdST != NULL && gAmdST->ConOut != NULL && gAmdST->ConOut->Mode != NULL &&
      gAmdST->ConOut->Mode->MaxMode > 0 && gAmdST->ConOut->SetMode != NULL) {
    gAmdST->ConOut->SetMode(gAmdST->ConOut, gAmdST->ConOut->Mode->MaxMode - 1);
  }

  if (gAmdST != NULL && gAmdST->ConOut != NULL &&
      gAmdST->ConOut->ClearScreen != NULL &&
      gAmdST->ConOut->ClearScreen != HookConOutClearScreen) {
    mOrigConOutClearScreen      = gAmdST->ConOut->ClearScreen;
    gAmdST->ConOut->ClearScreen = HookConOutClearScreen;
  }

  Status = gAmdBS->LocateProtocol(&mConsoleControlGuid, NULL, (VOID **)&ConsoleControl);
  if (!EFI_ERROR(Status) && ConsoleControl != NULL) {
    if (ConsoleControl->GetMode != HookConsoleControlGetMode) {
      mOrigConsoleGetMode     = ConsoleControl->GetMode;
      mOrigConsoleSetMode     = ConsoleControl->SetMode;
      ConsoleControl->GetMode = HookConsoleControlGetMode;
      ConsoleControl->SetMode = HookConsoleControlSetMode;
    }
    ConsoleControl->SetMode(ConsoleControl, EfiConsoleControlScreenGraphics);
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
BridgeDriverStop (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  ControllerHandle,
  IN UINTN                       NumberOfChildren,
  IN EFI_HANDLE                  *ChildHandleBuffer OPTIONAL
  )
{
  EFI_STATUS            Status;
  AMD_GOP_BRIDGE_DATA   *Bridge;
  EFI_UGA_DRAW_PROTOCOL *UgaDraw;

  Status = gAmdBS->HandleProtocol(
                     ControllerHandle,
                     &gEfiUgaDrawProtocolGuid,
                     (VOID **)&UgaDraw
                     );
  if (EFI_ERROR(Status) || UgaDraw == NULL) {
    return EFI_SUCCESS;
  }

  Bridge = BRIDGE_FROM_UGA(UgaDraw);
  if (Bridge->Signature != AMD_BRIDGE_SIGNATURE || Bridge->GopHandle != ControllerHandle) {
    return EFI_UNSUPPORTED;
  }

  if (mPrimaryBridge == Bridge) {
    mPrimaryBridge = NULL;
  }

  if (gAmdST != NULL && gAmdST->ConsoleOutHandle != NULL && gAmdST->ConsoleOutHandle != ControllerHandle) {
    gAmdBS->UninstallMultipleProtocolInterfaces(
              gAmdST->ConsoleOutHandle,
              &mAppleScreenInfoGuid,
              &Bridge->AppleScreenInfo,
              &mAppleGraphConfigGuid,
              &Bridge->AppleGraphConfig,
              NULL
              );
  }

  gAmdBS->UninstallMultipleProtocolInterfaces(
            ControllerHandle,
            &gEfiUgaDrawProtocolGuid,
            &Bridge->UgaDraw,
            &mAppleScreenInfoGuid,
            &Bridge->AppleScreenInfo,
            &mAppleGraphConfigGuid,
            &Bridge->AppleGraphConfig,
            &mConsoleOutDeviceGuid,
            NULL,
            NULL
            );

  gAmdBS->InstallProtocolInterface(
            &ControllerHandle,
            &gEfiGraphicsOutputProtocolGuid,
            EFI_NATIVE_INTERFACE,
            Bridge->Gop
            );

  gAmdBS->FreePool(Bridge);

  return EFI_SUCCESS;
}

EFI_DRIVER_BINDING_PROTOCOL gAmdGopBridgeDriverBinding = {
  BridgeDriverSupported,
  BridgeDriverStart,
  BridgeDriverStop,
  0x20,
  NULL,
  NULL
};


// TRANCHE 4B di 4B — ComponentName, OnReadyToBoot ed Entry Point EFI 1.10

STATIC CHAR16 *mDriverName = L"Universal Uga Bridge";

EFI_STATUS
EFIAPI
BridgeComponentNameGetDriverName (
  IN  EFI_COMPONENT_NAME_PROTOCOL *This,
  IN  CHAR8                       *Language,
  OUT CHAR16                      **DriverName
  )
{
  if (Language == NULL || DriverName == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (AsciiStrnCmp(Language, "eng", 3) != 0) {
    return EFI_UNSUPPORTED;
  }

  *DriverName = mDriverName;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
BridgeComponentNameGetControllerName (
  IN  EFI_COMPONENT_NAME_PROTOCOL *This,
  IN  EFI_HANDLE                  ControllerHandle,
  IN  EFI_HANDLE                  ChildHandle        OPTIONAL,
  IN  CHAR8                       *Language,
  OUT CHAR16                      **ControllerName
  )
{
  return EFI_UNSUPPORTED;
}

EFI_COMPONENT_NAME_PROTOCOL gAmdGopBridgeComponentName = {
  BridgeComponentNameGetDriverName,
  BridgeComponentNameGetControllerName,
  "eng"
};

STATIC EFI_EVENT mGopNotifyEvent        = NULL;
STATIC VOID      *mGopNotifyRegistration = NULL;
STATIC EFI_EVENT mReadyToBootEvent      = NULL;

VOID
EFIAPI
OnGopProtocolInstalled (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  UINTN      GopCount   = 0;
  EFI_HANDLE *GopHandles = NULL;
  UINTN      Idx;

  if (!EFI_ERROR(gAmdBS->LocateHandleBuffer(
                           ByProtocol,
                           &gEfiGraphicsOutputProtocolGuid,
                           NULL,
                           &GopCount,
                           &GopHandles
                           )) && GopHandles != NULL) {
    for (Idx = 0; Idx < GopCount; Idx++) {
      BridgeDriverStart(&gAmdGopBridgeDriverBinding, GopHandles[Idx], NULL);
    }
    gAmdBS->FreePool(GopHandles);
  }
}

VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  EFI_UGA_DRAW_PROTOCOL        *SplitterUga    = NULL;
  EFI_CONSOLE_CONTROL_PROTOCOL *ConsoleControl = NULL;
  VOID                         *ExistingProto  = NULL;

  if (gAmdST == NULL || gAmdBS == NULL) {
    return;
  }

  if (mPrimaryBridge == NULL) {
    UINTN      PciCount   = 0;
    EFI_HANDLE *PciHandles = NULL;
    UINTN      Idx;

    if (!EFI_ERROR(gAmdBS->LocateHandleBuffer(
                             ByProtocol,
                             &gEfiPciIoProtocolGuid,
                             NULL,
                             &PciCount,
                             &PciHandles
                             )) && PciHandles != NULL) {
      for (Idx = 0; Idx < PciCount; Idx++) {
        EFI_PCI_IO_PROTOCOL *PciIo = NULL;
        UINT8               BaseClass = 0;

        if (!EFI_ERROR(gAmdBS->HandleProtocol(PciHandles[Idx], &gEfiPciIoProtocolGuid, (VOID **)&PciIo)) &&
            PciIo != NULL && PciIo->Pci.Read != NULL) {
          PciIo->Pci.Read(PciIo, EfiPciIoWidthUint8, 0x0B, 1, &BaseClass);
          if (BaseClass == 0x03) {
            gAmdBS->ConnectController(PciHandles[Idx], NULL, NULL, TRUE);
          }
        }
      }
      gAmdBS->FreePool(PciHandles);
    }
  }

  if (mPrimaryBridge == NULL) {
    return;
  }

  if (gAmdST->ConsoleOutHandle != NULL && gAmdST->ConsoleOutHandle != mPrimaryBridge->GopHandle) {
    if (!EFI_ERROR(gAmdBS->HandleProtocol(gAmdST->ConsoleOutHandle, &gEfiUgaDrawProtocolGuid, (VOID **)&SplitterUga))) {
      if (SplitterUga != &mPrimaryBridge->UgaDraw) {
        gAmdBS->ReinstallProtocolInterface(
                  gAmdST->ConsoleOutHandle,
                  &gEfiUgaDrawProtocolGuid,
                  SplitterUga,
                  &mPrimaryBridge->UgaDraw
                  );
      }
    }

    if (EFI_ERROR(gAmdBS->HandleProtocol(gAmdST->ConsoleOutHandle, &mAppleScreenInfoGuid, &ExistingProto))) {
      gAmdBS->InstallMultipleProtocolInterfaces(
                &gAmdST->ConsoleOutHandle,
                &mAppleScreenInfoGuid,
                &mPrimaryBridge->AppleScreenInfo,
                NULL
                );
    }
  }

  if (mCurrentConsoleMode == EfiConsoleControlScreenGraphics) {
    if (!EFI_ERROR(gAmdBS->LocateProtocol(&mConsoleControlGuid, NULL, (VOID **)&ConsoleControl)) &&
        ConsoleControl != NULL && ConsoleControl->SetMode != NULL) {
      ConsoleControl->SetMode(ConsoleControl, EfiConsoleControlScreenGraphics);
    }
    ClearPrimaryScreen();
  }
}

EFI_STATUS
EFIAPI
UgaDriverEntryPoint (
  IN EFI_HANDLE       ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;

  gAmdImageHandle = ImageHandle;
  gAmdST          = SystemTable;
  gAmdBS          = SystemTable->BootServices;

  if (gAmdBS->StartImage != HookStartImage) {
    mOrigStartImage    = gAmdBS->StartImage;
    gAmdBS->StartImage = HookStartImage;
  }

  gAmdGopBridgeDriverBinding.ImageHandle         = ImageHandle;
  gAmdGopBridgeDriverBinding.DriverBindingHandle = ImageHandle;

  Status = gAmdBS->InstallMultipleProtocolInterfaces(
                     &ImageHandle,
                     &gEfiDriverBindingProtocolGuid,
                     &gAmdGopBridgeDriverBinding,
                     &gEfiComponentNameProtocolGuid,
                     &gAmdGopBridgeComponentName,
                     NULL
                     );
  if (EFI_ERROR(Status)) {
    return Status;
  }

  Status = gAmdBS->CreateEvent(
                     EVT_NOTIFY_SIGNAL,
                     TPL_CALLBACK,
                     OnGopProtocolInstalled,
                     NULL,
                     &mGopNotifyEvent
                     );
  if (!EFI_ERROR(Status) && mGopNotifyEvent != NULL) {
    gAmdBS->RegisterProtocolNotify(
              &gEfiGraphicsOutputProtocolGuid,
              mGopNotifyEvent,
              &mGopNotifyRegistration
              );
  }

  OnGopProtocolInstalled(NULL, NULL);

  gAmdBS->CreateEvent(
            0x00000203,
            TPL_CALLBACK,
            OnReadyToBoot,
            NULL,
            &mReadyToBootEvent
            );

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
_ModuleEntryPoint (
  IN EFI_HANDLE       ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  return UgaDriverEntryPoint(ImageHandle, SystemTable);
}
