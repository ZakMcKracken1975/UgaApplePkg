# UgaApple — Universal UGA Apple Bootpicker Enabler on UEFI GOP Video Board for Mac Pro 3.1 (EFI 1.10)

**UgaApple** is a lightweight, standalone **EFI 1.10-compliant** UEFI driver designed to be embedded into standard PC GPU Option ROMs (such as AMD Polaris / RX 580) to provide native pre-boot graphics support on legacy Intel Macs running **Apple EFI 1.10** firmware (e.g., **Mac Pro 3,1**).

---

## Features

* **Pure EFI 1.10 Compatibility:** Written strictly against the Intel EFI 1.10 specification (no UEFI 2.0+ dependencies such as `CreateEventEx`).
* **Native Apple BootPicker & Boot Screen:** Bridges standard UEFI `EFI_GRAPHICS_OUTPUT_PROTOCOL` (GOP) to `EFI_UGA_DRAW_PROTOCOL`, `APPLE_SCREEN_INFO_PROTOCOL`, and `APPLE_GRAPH_CONFIG_PROTOCOL` at full native display resolution (up to 2560×1600, keeping unpadded framebuffer strides).
* **Full Support for Blessed / Fast Boot Restarts:** Hooks legacy `EVT_SIGNAL_READY_TO_BOOT` (`0x00000203`) to wake and connect PCI Display Controllers (`Class 0x03`) even when Apple's BDS skips console initialization during direct `bless` restarts (OS X Installers, Startup Disk selection, Snow Leopard, Lion, etc.).
* **EFI Shell & Legacy OS Friendly:** Automatically switches between Apple Graphics Mode (`0xBFBFBF` boot background) for `boot.efi` / `BootPicker` and clean Text Mode for UEFI utilities / EFI Shell, while preserving Legacy CSM boot (e.g., Windows).
* **Apple Device Tree Property Injection:** Injects `AAPL,boot-display`, `device_type`, and `model` onto the parent PCI handle via `EFI_DEVICE_PROPERTIES_PROTOCOL`.

---

## Project Structure

```text
UgaApplePkg/
├── UgaApple.dsc    # EDK2 Platform Description file
├── UgaApple.inf    # EDK2 Module Information file
├── UgaApple.h      # Protocol definitions (UGA, AppleScreenInfo, AppleGraphConfig, ConsoleControl)
└── UgaApple.c      # Driver implementation
```

---

## Building from Source

### Prerequisites
* **EDK2** (`edk2-stable201903` or EFI 1.10 compatible)
* **Xcode / Clang** (macOS) or **GCC** (Linux)

### Build Steps
1. Copy the `UgaApplePkg` folder into the root of your EDK2 workspace.
2. Initialize the EDK2 build environment:
   ```bash
   source edksetup.sh
   ```
3. Compile the `X64` release binary:
   ```bash
   build -p UgaApplePkg/UgaApple.dsc -a X64 -t XCODE5 -b RELEASE
   ```
   *(On Linux with GCC, replace `-t XCODE5` with `-t GCC5`.)*
4. The compiled UEFI driver will be generated at:
   ```text
   Build/UgaApple/RELEASE_XCODE5/X64/UgaApple.efi
   ```

---

## Technical Notes & SPI Flash Layout (Important)

### Why Flash the GPU Instead of the Mac Pro 3,1 BootROM?
Unlike the Mac Pro 4,1/5,1—which uses a standard **SOIC-8 SPI flash** chip easily recoverable with a cheap CH341A clip—the **Mac Pro 1,1 / 2,1 / 3,1** stores its BootROM on an **Intel/SST Firmware Hub (FWH) in a soldered TSOP-40 package** connected directly to the Southbridge. Bricking the Mac Pro 3,1 motherboard requires hot-air desoldering and a professional FWH programmer.

Embedding **UgaApple** directly into the GPU's Option ROM keeps your Mac Pro logic board 100% untouched. Even if something goes wrong while flashing the GPU, recovery is straightforward via the card's Dual-BIOS switch, a secondary GPU, or an inexpensive SOIC-8 SPI programmer (such as CH341A).

### Dispelling the `0x20000` (128 KB) Option ROM Myth
A common misconception in the community is that GPU Option ROMs cannot extend past offset `0x20000` (128 KB). In reality, the EFI PCI Bus Driver follows the `Image Length` chain across PCI Data Structures (`PCIR`) well beyond `0x20000` until it hits the `Last Image` flag (`0x80`).

What actually causes bricks when extending a VBIOS is **truncating the ROM to 128 KB** or **overwriting board-specific data/signatures stored at the very end of the SPI flash chip**. On a typical 256 KB (`0x40000`) AMD Polaris (RX 400/500) SPI flash, the layout looks like this:

| Offset Range | Size | Contents | Safe to Modify? |
| :--- | :--- | :--- | :--- |
| `0x00000` – `0x0EBFF | 59 KB | Legacy x86 VBIOS (`Code Type 0x00`) + core AtomBIOS tables | Keep intact |
| `0xEC00` – `0x1D1FF` | 58 KB | Original AMD GOP (`Code Type 0x03`) + padding | Clear `Last Image` bit (`0x80` → `0x00`) & fix checksum |
| `0x1D200` – `0x37FFF` | 107 KB | Empty space (`0xFF` padding) | **Yes — safe area for appending `UgaApple.rom`** |
| `0x38000` – `0x3FFFF` | 32 KB | Extended AtomBIOS / DCB data, SMU/PSP signatures, vendor calibration | **DO NOT OVERWRITE** (preserves card stability & boot) |

**Best Practices for Safe Injection:**
1. **Always dump the full SPI chip** (e.g., 256 KB or 512 KB, not just the first 128 KB) before making any modifications.
2. **Append `UgaApple.rom` right after the original GOP** (within the `0xFF` padding region) while preserving the exact total file size and the trailing data block (`0x38000`–`0x3FFFF`).
3. **Never resize or truncate** the final `.rom` image below the original SPI flash size before flashing.


## Packaging into a GPU Option ROM

To embed `UgaApple.efi` into a GPU VBIOS alongside the existing Legacy BIOS and GOP images:

1. Convert `UgaApple.efi` into a PCI Option ROM image using EDK2's `EfiRom` tool (replace `<VID>` and `<DID>` with your GPU's PCI Vendor and Device IDs, e.g. `-f 0x1002 -i 0x67DF` for AMD RX 580):
   ```bash
   EfiRom -f 0x1002 -i 0x67DF -l 0x30000 -ec UgaApple.efi -o UgaApple.rom
   ```
2. Append `UgaApple.rom` to your GPU's original GOP (ensuring the `Last Image` indicator bit in the preceding PCI Data Structure is cleared and the total size fits your GPU's SPI flash chip, e.g. 256 KB / 512 KB).
3. Flash the resulting combined ROM onto the GPU using `amdvbflash` or an external SPI programmer (such as CH341A).

> **Disclaimer:** Modifying and flashing GPU firmware carries a risk of bricking your graphics card. Always keep a verified backup of your original VBIOS and ensure you have a recovery method (dual-BIOS switch, secondary GPU, or SPI flash programmer) before flashing.

---

## License

This project is released as open-source software under the **BSD-2-Clause License**. See the `LICENSE` file for details.
