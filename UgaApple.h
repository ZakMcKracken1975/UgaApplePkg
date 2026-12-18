#ifndef _UGA_APPLE_H_
#define _UGA_APPLE_H_

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Protocol/UgaDraw.h>
#include <Protocol/DriverBinding.h>
#include <Protocol/ComponentName.h>
#include <Protocol/PciIo.h>
#include <Protocol/DevicePath.h>

// AppleScreenInfo Protocol (Mac pre-2009 / Mac Pro 3,1)
#define APPLE_SCREEN_INFO_PROTOCOL_GUID \
  { 0xE316E100, 0x0751, 0x4C49, { 0x90, 0x56, 0x48, 0x6C, 0x7E, 0x47, 0x29, 0x03 } }

// AppleGraphConfig Protocol (Richiesto da BootPicker e boot.efi su EFI 1.10)
#define APPLE_GRAPH_CONFIG_PROTOCOL_GUID \
  { 0x03622D6D, 0x362A, 0x4E47, { 0x97, 0x10, 0xC2, 0x38, 0xB2, 0x37, 0x5D, 0x01 } }

// EFI Console Control Protocol (EFI 1.10 / Intel Framework)
#define EFI_CONSOLE_CONTROL_PROTOCOL_GUID \
  { 0xF42F7782, 0x012E, 0x4C12, { 0x99, 0x56, 0x49, 0xF9, 0x43, 0x04, 0xF7, 0x21 } }

// EFI Console Out Device Tag GUID
#define EFI_CONSOLE_OUT_DEVICE_GUID \
  { 0xD3B36F2C, 0xD551, 0x11D4, { 0x9A, 0x46, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D } }

extern EFI_HANDLE        gAmdImageHandle;
extern EFI_SYSTEM_TABLE  *gAmdST;
extern EFI_BOOT_SERVICES *gAmdBS;

typedef struct _APPLE_SCREEN_INFO_PROTOCOL APPLE_SCREEN_INFO_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *GetAppleScreenInfo) (
  IN  APPLE_SCREEN_INFO_PROTOCOL *This,
  OUT UINT64                     *BaseAddress,
  OUT UINT64                     *FrameBufferSize,
  OUT UINT32                     *BytesPerRow,
  OUT UINT32                     *Width,
  OUT UINT32                     *Height,
  OUT UINT32                     *Depth
  );

struct _APPLE_SCREEN_INFO_PROTOCOL {
  GetAppleScreenInfo GetInfo;
};

typedef struct _APPLE_GRAPH_CONFIG_PROTOCOL APPLE_GRAPH_CONFIG_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *APPLE_GRAPH_CONFIG_RESTORE_CONFIG) (
  IN APPLE_GRAPH_CONFIG_PROTOCOL *This,
  IN UINT32                      Unknown1,
  IN UINT32                      Unknown2,
  IN VOID                        *Unknown3,
  IN VOID                        *Unknown4
  );

struct _APPLE_GRAPH_CONFIG_PROTOCOL {
  UINT64                            Version;
  APPLE_GRAPH_CONFIG_RESTORE_CONFIG RestoreConfig;
};

typedef struct _EFI_CONSOLE_CONTROL_PROTOCOL EFI_CONSOLE_CONTROL_PROTOCOL;

typedef enum {
  EfiConsoleControlScreenText,
  EfiConsoleControlScreenGraphics,
  EfiConsoleControlScreenMaxValue
} EFI_CONSOLE_CONTROL_SCREEN_MODE;

typedef
EFI_STATUS
(EFIAPI *EFI_CONSOLE_CONTROL_PROTOCOL_GET_MODE) (
  IN  EFI_CONSOLE_CONTROL_PROTOCOL    *This,
  OUT EFI_CONSOLE_CONTROL_SCREEN_MODE *Mode,
  OUT BOOLEAN                         *GopUgaExists OPTIONAL,
  OUT BOOLEAN                         *StdInLocked  OPTIONAL
  );

typedef
EFI_STATUS
(EFIAPI *EFI_CONSOLE_CONTROL_PROTOCOL_SET_MODE) (
  IN EFI_CONSOLE_CONTROL_PROTOCOL     *This,
  IN EFI_CONSOLE_CONTROL_SCREEN_MODE  Mode
  );

typedef
EFI_STATUS
(EFIAPI *EFI_CONSOLE_CONTROL_PROTOCOL_LOCK_STD_IN) (
  IN EFI_CONSOLE_CONTROL_PROTOCOL     *This,
  IN CHAR16                           *Password
  );

struct _EFI_CONSOLE_CONTROL_PROTOCOL {
  EFI_CONSOLE_CONTROL_PROTOCOL_GET_MODE    GetMode;
  EFI_CONSOLE_CONTROL_PROTOCOL_SET_MODE    SetMode;
  EFI_CONSOLE_CONTROL_PROTOCOL_LOCK_STD_IN LockStdIn;
};

// Apple Device Properties Protocol (Iniezione Device Tree EFI)
#define EFI_DEVICE_PROPERTIES_PROTOCOL_GUID \
  { 0x91BD12FE, 0xF6C3, 0x44FB, { 0xA5, 0xB7, 0x51, 0x22, 0xAB, 0x30, 0x3A, 0x0E } }

typedef struct _EFI_DEVICE_PROPERTIES_PROTOCOL EFI_DEVICE_PROPERTIES_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *EFI_GET_DEVICE_PROPERTIES) (
  IN     EFI_DEVICE_PROPERTIES_PROTOCOL *This,
  OUT    VOID                           *Buffer,
  IN OUT UINTN                          *Size
  );

typedef
EFI_STATUS
(EFIAPI *EFI_SET_DEVICE_PROPERTY) (
  IN EFI_DEVICE_PROPERTIES_PROTOCOL *This,
  IN EFI_DEVICE_PATH_PROTOCOL       *DevicePath,
  IN CHAR16                         *Name,
  IN VOID                           *Value,
  IN UINTN                          Size
  );

typedef
EFI_STATUS
(EFIAPI *EFI_REMOVE_DEVICE_PROPERTY) (
  IN EFI_DEVICE_PROPERTIES_PROTOCOL *This,
  IN EFI_DEVICE_PATH_PROTOCOL       *DevicePath,
  IN CHAR16                         *Name
  );

struct _EFI_DEVICE_PROPERTIES_PROTOCOL {
  UINT64                     Version;
  EFI_GET_DEVICE_PROPERTIES  GetDeviceProperties;
  EFI_SET_DEVICE_PROPERTY    SetDeviceProperty;
  EFI_REMOVE_DEVICE_PROPERTY RemoveDeviceProperty;
};


#endif

