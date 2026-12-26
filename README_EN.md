# FiiO M21 GKI kernel

A custom kernel for the FiiO M21 (Snapdragon 680 / SM6225, FW 1.1.0 and 1.1.1, Android 13), built from Google's Android Common Kernel `android13-5.15`. It loads all of the stock vendor modules unmodified. 中文：[README.md](README.md)

The M21 is FiiO's Android portable music player (Snapdragon 680 / SM6225, Android 13). This kernel is built from Google's Android Common Kernel (ACK) `android13-5.15` and can replace the kernel in the stock boot partition directly; all stock driver modules load unchanged. For the complete build steps, the reasoning behind them and the debugging record, see [docs/M21-Kernel-Guide_EN.md](docs/M21-Kernel-Guide_EN.md).

## Background

- **GKI**: the kernel of an Android 13 device has two parts: the generic kernel image (boot partition) and the vendor's driver modules (the `.ko` files in the vendor_boot, vendor_dlkm and system_dlkm partitions). As long as the interface the kernel offers to modules stays the same, only the boot partition needs replacing and the stock modules still load.
- **KMI and CRCs**: the symbol interface the kernel offers to modules is called the KMI. Every exported symbol carries a CRC computed from its types; a module compares them when it loads and refuses to load on a mismatch. Every build of this project is compared against the reference in `kmi/` to make sure no CRC changes.
- **Stock kernel**: FiiO's kernel is ACK 5.15.41 plus FiiO's changes, and its source is not public. This project uses a newer public ACK instead, restores FiiO's changes to the kernel itself with patches (keys, USB DAC mode, external USB DACs and more; Section 2.5 of the guide lists them), and enables the drivers that the stock kernel builds in although its config does not show them (`i2c-gpio`, NTFS). Sections 2 and 8 of the guide explain why.
- **Branches**: `main` holds the kernel, scripts and documentation; `vendor-modules` rebuilds the stock modules from public sources, which the slim kernel needs (see "Slim variant").

## Before you start

- **Risk**: flashing the boot partition can leave the device unable to boot. You need an unlocked bootloader and should know adb and fastboot. Always boot temporarily first (`fastboot boot`, RAM only) and back up the current boot partition before flashing; Section 7.6 of the guide covers restoring.
- **Supported firmware**: FW 1.1.0 and 1.1.1. For any other version, repeat the module verification with that firmware first (Sections 4 and 6 of the guide).
- **No prebuilt images**: you build the kernel yourself. The GitHub Actions artifacts only check that it builds (see "Build") and must not be flashed.
- **Where to start reading**:
  - To build and flash: "Requirements", "Build" and "Booting and Flashing" on this page; Sections 3–7 of the guide have the details of every step.
  - To understand why the changes are needed: Section 2 of the guide (facts about the device and the stock firmware) and Section 8 (the debugging record).
  - To maintain or upgrade: "Tracking Upstream" on this page.

## Contents

| Path | Description |
|---|---|
| `UPSTREAM` | Upstream URL, branch, commit, version, KMI generation, `LOCALVERSION`, and the built-in KernelSU version |
| `patches/` | Patches applied to the upstream commit (`git format-patch` format; Section 5 of the guide describes each one; 0004 is the optional KernelSU hook, see "Built-in KernelSU") |
| `config/m21.config` | Complete kernel config: the stock config with `CONFIG_I2C_GPIO=y`, `CONFIG_NTFS_FS=y` (read-only) and `CONFIG_QUECTEL_DEVINFO=y` added and `MODULE_SIG` and `TRIM_UNUSED_KSYMS` disabled |
| `config/m21-slim.fragment` | Optional slim settings applied on top of `m21.config` (see "Slim variant") |
| `kmi/vmlinux.symvers` | KMI reference: every build is compared against it; neither CRCs nor namespaces may change |
| `kmi/vmlinux-slim.symvers` | KMI reference for the slim variant |
| `scripts/build.sh` | Checks the environment, applies patches, builds `Image`, and runs the KMI comparison |
| `scripts/check-kmi.py` | Compares the CRCs, namespaces and exports of a `vmlinux.symvers` with a reference (`build.sh` runs it) |
| `scripts/pack.sh` | Packages boot.img using the stock parameters (header v4 with an AVB footer) |
| `scripts/prepare-stock-modules.sh` | Extracts modules from vendor_boot, vendor_dlkm, and system_dlkm in the stock firmware |
| `scripts/verify-all-modules.py` | Verifies compatibility of all stock modules offline (CRCs, unresolved symbols, duplicate exports, namespaces, and load order) |
| `scripts/test_verify_all_modules.py` | Unit tests for `verify-all-modules.py` (`cd scripts && python3 -m unittest test_verify_all_modules`) |
| `scripts/test-patch-sims.sh`, `scripts/sim/` | Host regression tests for the FiiO logic of 0003 (HOLD, wakeup keys) and 0005 (USB DAC uevents): the functions are cut out of the patched source tree and run against stubbed kernel APIs (`SRC=<ACK tree> scripts/test-patch-sims.sh`) |
| `.github/workflows/build.yml` | GitHub Actions: builds the four combinations automatically and runs the KMI check (see "Build") |
| `scripts/check-upstream.sh` | Checks whether ACK or KernelSU has a version newer than `UPSTREAM` (run weekly by `.github/workflows/upstream-check.yml`) |
| `scripts/update-upstream.sh` | Rebases the patches onto a new upstream tag or commit and updates `UPSTREAM`, `patches/`, and the config |
| `vendor/`, `scripts/{fetch,build,compare}-vendor-*`, `scripts/mkimg.sh` | Rebuilds the Qualcomm vendor modules (msm-kernel in-tree + techpacks) from public CodeLinaro sources and compares them with stock: 266 of 275 are identical; all 36 FiiO/Quectel private modules are also reconstructed from the stock binaries (see [vendor/README_EN.md](vendor/README_EN.md)) |
| `ksu-modules/m21-deep-idle/` | Optional KernelSU module: turns CPU deep idle, which the stock firmware disables, back on (see "CPU deep idle") |
| `ksu-modules/m21-uac-fix/` | Optional KernelSU module: fixes the computer not detecting the M21 in USB DAC mode (see "USB DAC mode") |

## Requirements

- Linux or WSL2 with `git make bc bison flex perl python3 openssl-devel elfutils-libelf-devel dwarves cpio lz4 kmod` installed (Fedora/CentOS package names).
- AOSP prebuilt clang **r450784e** in `~/toolchains/clang-r450784e` (see Section 3 of the guide for download instructions).
- AOSP [mkbootimg](https://android.googlesource.com/platform/system/tools/mkbootimg) and [avbtool.py](https://android.googlesource.com/platform/external/avb), under `~/tools/` by default.
- [Android platform-tools](https://developer.android.com/tools/releases/platform-tools) (adb, fastboot) for booting and flashing. With WSL2, run them on the Windows side, because WSL2 does not see USB devices by default.
- The stock FW 1.1.1 (or 1.1.0) `payload.bin` and the images extracted from it, placed in `~/m21-fw/` (see Section 4 of the guide). These are needed only for module verification. Section 2.4 of the guide lists what changed in 1.1.1.

## Build

```bash
. ./UPSTREAM
git init -q ~/kernel-common && git -C ~/kernel-common remote add origin "$UPSTREAM_URL"
git -C ~/kernel-common fetch --depth 1 origin "$UPSTREAM_COMMIT"
git -C ~/kernel-common switch -q -c m21 FETCH_HEAD

scripts/build.sh                     # Apply patches, build, and compare against kmi/ (about 12 minutes on 16 cores)
scripts/prepare-stock-modules.sh     # Optional: prepare the stock modules
sudo python3 scripts/verify-all-modules.py --kernel-config ~/out-m21/.config ~/out-m21/vmlinux.symvers
scripts/pack.sh                      # Generate dist/M21-boot-<release>.img
```

Paths can be overridden using environment variables: `SRC`, `OUT`, `CLANG`, `DIST`, `FW`, `MKBOOTIMG_DIR`, and `AVBTOOL`.

On every push to main or pull request (except ones that only change docs or `ksu-modules/`), GitHub Actions builds the regular and slim variants, each with and without built-in KernelSU, in four jobs with the same `scripts/build.sh`; each job runs the KMI check and packs with `scripts/pack.sh`. The Image, boot.img, `vmlinux.symvers` and build log are kept as the run's Artifacts for 14 days. CI builds with `LTO=thin` (ThinLTO): the release's full-LTO link of vmlinux needs about 28 GB of memory and a free GitHub runner has 16 GB. ThinLTO peaks at about 6 GB and gives the same KMI CRCs, but its Image is not the release binary: it is for checking only, do not flash it. CI uses only the public ACK source, AOSP clang and packing tools, not the stock firmware, so it does not run the offline verification of the stock modules. The commit ID in the release string differs from a local build. You can also start it by hand with "Run workflow" on the Actions page.

## Booting and Flashing

Boot temporarily first, and flash only after confirming that everything works. Before flashing, always back up the current boot partition with root access; see Section 7 of the guide for detailed steps.

```bash
adb reboot bootloader
fastboot boot dist/M21-boot-*.img                 # Load into RAM only; rebooting restores the original kernel
fastboot getvar current-slot                      # Confirm the slot before flashing it
fastboot flash boot_<slot> dist/M21-boot-*.img
```

## Verification status

- **Regular kernel with the stock modules**: boots both when booted temporarily and after flashing, and loads as many modules as stock (310). Touch, keys, headphone output, volume, USB adb, charging, Wi-Fi, Bluetooth and DSD playback work. There are 6 boot WARNINGs, all from stock modules; with the fixed rebuilt modules of the `vendor-modules` branch there are none.
- **Slim kernel (with built-in KernelSU) with the rebuilt modules**: 310 modules load, 0 boot WARNINGs, the functions above work, and KernelSU gives root.
- **FW 1.1.1 stock modules**: the offline verification against the regular kernel passes; not yet tested on a device.
- **5.15.227 (the current upstream version)**: all four combinations build and pass the KMI check, and so does the offline verification of the 1.1.0 and 1.1.1 stock modules against the regular kernel; the rebuilt modules of `vendor-modules` (regular and slim) pass the offline check done when packing. On 2026-12-26 the slim variant (with built-in KernelSU) was booted with `fastboot boot`, together with the rebuilt FW 1.1.1 modules flashed earlier for 5.15.223: 310 modules load, 0 boot WARNINGs, and touch, keys, HOLD, headphone output (including DSD), Bluetooth, Wi-Fi, charging and waking after the screen turns off work. Not tested yet: flashing it to boot, the regular variant, the rebuilt modules built for 5.15.227, and deep system suspend (never entered during the test). The other device results in this section come from 5.15.223 or earlier.
- **Patches 0005–0011, slim kernel + built-in KernelSU + FW 1.1.1 rebuilt modules**: 310 modules load, 0 boot WARNINGs. In USB DAC mode (with `m21-uac-fix`) Windows plays sound, PCM rate changes from 44.1k to 384k work, and DoP DSD64 switches the output to DSD; `/proc/quec_*`, NTFS and microSD (detected about 10 s into boot) work.
- **USB DAC limitations**: like stock, the M21 offers the computer rates up to 384 kHz only and takes the rate from the size of the first packet. If the computer resamples the audio (for example Windows shared mode fixed at 384 kHz), DoP DSD128 turns into noise; play it through ASIO or WASAPI exclusive mode. The 705.6/768 kHz rates of patch 0006 are converted to 192 kHz before the DAC in local playback, and in USB DAC mode the computer does not send them, so they are not used yet.
- **Patch 0010, FW 1.1.1 + the 5.15.223 kernel**: tested with a FiiO KA15. When FiiO Music takes the DAC in its exclusive mode (usbfs), the sound card disappears from the system. After a force-stop of FiiO Music the interface goes straight back to `snd-usb-audio` without replugging, and other programs can then play 44.1k to 768k sources (the system sends 384k at most). Only this DAC, and only release by ending the app, were tested.
- **Not yet verified**: long suspend/resume and playback runs; DSD128 through ASIO; devices with SELinux enforcing.

## Tracking Upstream

There are two kinds of upstream branch to follow; `UPSTREAM_REF` records which one is in use:

- **The development branch `android13-5.15`** (in use): every fix ACK merges lands here first. It is the newest, but has not had the batch testing of a release.
- **Release branches** `android13-5.15-<year>-<month>`: cut from the development branch about once per quarter (months `03`, `06`, `09`, `12`), none with a matching tag.

`scripts/check-upstream.sh` lists new commits on `UPSTREAM_REF` and new KernelSU tags; when following a release branch it also lists newer release branches. It exits 1 when there is an update; `.github/workflows/upstream-check.yml` runs it every Monday, and a run with an update fails, so GitHub e-mails the repository owner (scheduled runs use the default branch only, and GitHub pauses them after 60 days without repository activity). The kernel.org 5.15 LTS has ended (its last release is 5.15.227); ACK merges and maintains it from here on, so do not merge LTS releases yourself, as that can change the KMI.

For example, to move to the newest commit of the development branch (to follow a release branch instead, pass a name such as `android13-5.15-2027-03`):

```bash
scripts/update-upstream.sh android13-5.15
#   exit 0: done; exit 2: config changed, review config/m21.config.new; exit 1: patch conflict or KMI generation changed
#   On a patch conflict: resolve it in ~/kernel-common, run git am --continue, then re-run with the same argument; it continues with the next patch
scripts/build.sh                     # The KMI comparison must pass (crc_diff=0, ns_diff=0, removed=0)
sudo python3 scripts/verify-all-modules.py --kernel-config ~/out-m21/.config ~/out-m21/vmlinux.symvers
scripts/pack.sh && fastboot boot dist/M21-boot-*.img      # Check boot, USB, audio, Wi-Fi, and Bluetooth on the device
cp ~/out-m21/vmlinux.symvers kmi/vmlinux.symvers          # Update the reference only after confirming compatibility
git add -A && git commit -m "Rebase onto <branch>"
```

If you use the slim variant, also:

```bash
VARIANT=slim scripts/build.sh        # if it stops with "olddefconfig overrode slim options", review and update config/m21-slim.fragment
cp ~/out-m21-slim/vmlinux.symvers kmi/vmlinux-slim.symvers   # if crc_diff is not 0, every rebuilt module must be rebuilt again
```

On the vendor-modules branch, regenerate `vendor/bengal-m21-slim.config` for any fragment change (the command is in its header) and rebuild every module with `SLIM=1`. If the gpiolib-quectel export CRCs change, update `vendor/symvers/quectel-slim.symvers` too.

**Important notes**
- **`KMI_GENERATION` must remain 8**. The stock modules were built for android13-5.15 KMI 8; `update-upstream.sh` stops immediately if the generation changes.
- After updating, confirm that `CONFIG_I2C_GPIO=y` is still enabled, and check with root access that no device is stuck at `waiting_for_supplier=1`. Without i2c-gpio, USB fails and the device resets during boot (see Section 8 of the guide for the cause).
- The source tree must be clean with all changes committed when building, so the version string is `<version>-m21-android13-8-g<commit>`, without `-dirty`.

## Slim variant

`VARIANT=slim scripts/build.sh` applies `config/m21-slim.fragment` on top of `m21.config`:

- Turns off features the M21 does not use: HiSilicon/Allwinner platforms, KVM and virtio/vhost/vsock, TIPC, IEEE 802.15.4/6LoWPAN, CAN, WireGuard, NFC, `IKHEADERS`, `DEBUG_INFO_BTF`.
- Turns off hardware the M21 does not have: other SoCs' PCIe/UART, the ARM reference PL011/PL030/PL031/SCPI, PCI UFS/DWC3/EHCI, the PS/2 keyboard, USB network adapters and webcams, IR receivers, specialty HID devices (Nintendo, Steam, Wiimote, Wacom and others) and Broadcom Bluetooth. This group changes no CRC, and no module uses the exports it removes. `HID_PLAYSTATION`, `HID_SONY`, `INPUT_JOYSTICK` and `JOYSTICK_XPAD` stay, as the Android 13 FCM (level 7) requires them.
- Enables Multi-Gen LRU at boot (`CONFIG_LRU_GEN_ENABLED=y`).
- Kept on purpose: KASAN, KPROBES, KFENCE (modules import their symbols), and L2TP, PPPOL2TP, PPTP, which the Android 13 FCM requires. Before turning off more options, check the 5.15 kernel requirements in `/system/etc/vintf/compatibility_matrix.7.xml` of the stock system partition, and that no module uses the exports that disappear.

`Image` shrinks from 46.4 MB to 35.4 MB; with the first group alone, `MemTotal` already grew by about 9.4 MB on the device.

**Stock modules do not load on the slim variant.** Turning off `DEBUG_INFO_BTF` changes `struct module`, and with it the CRCs of about 9,800 KMI symbols. All vendor_boot, vendor_dlkm and system_dlkm modules must be rebuilt with the same options (`vendor-modules` branch, `SLIM=1 scripts/build-vendor-modules.sh`) and flashed with a matching vbmeta. Flashing only boot.img will not boot.

```bash
VARIANT=slim scripts/build.sh        # outputs to ~/out-m21-slim and dist-slim/, KMI checked against kmi/vmlinux-slim.symvers
scripts/pack.sh dist-slim/Image      # generates dist-slim/M21-boot-<release>.img
```

## Built-in KernelSU

`KSU=1 scripts/build.sh` builds [KernelSU](https://kernelsu.org) into the kernel, so boot.img no longer needs patching with another tool to get root. The KernelSU version is pinned by `KSU_TAG`/`KSU_COMMIT` in `UPSTREAM`. Patch 0004 reads KernelSU's Kconfig only when `drivers/kernelsu` exists; `build.sh` creates that link with `KSU=1` and removes it otherwise, so builds without KernelSU are unaffected. KernelSU uses kprobes only and changes no exported symbol: the KMI check still gives `crc_diff=0`, and it combines with `VARIANT=slim`.

```bash
. ./UPSTREAM
git clone --filter=blob:none "$KSU_URL" ~/KernelSU   # not --depth: the version is the commit count
git -C ~/KernelSU checkout "$KSU_TAG"
KSU=1 scripts/build.sh                     # output in ~/out-m21-ksu and dist-ksu/
VARIANT=slim KSU=1 scripts/build.sh        # slim: ~/out-m21-slim-ksu and dist-slim-ksu/
scripts/pack.sh dist-ksu/Image
```

After flashing boot, install the KernelSU Manager of the same version as `KSU_TAG` from KernelSU's GitHub releases and grant root to apps in it. The kernel carries the signature hash of the official Manager and accepts only that app. If boot was patched with APatch before, `/data/adb/ap` and `/data/adb/apd` stay on the device; they do not affect KernelSU.

## CPU deep idle (KernelSU module)

The stock `/vendor/bin/init.kernel.post_boot-bengal.sh` ends with `configure_performance_parameters`, which sets `/sys/devices/system/cpu/qcom_lpm/parameters/sleep_disabled` to `Y` (comment in the script: disable low power mode). Idle CPUs then only use WFI and never enter C3 or the cluster's deeper states. The `-iot` variant of the script for another SoC, in the same directory, writes `N` at the same place. This is a vendor setting, not the kernel's, so a KernelSU module handles it and no partition is changed.

`service.sh` in `ksu-modules/m21-deep-idle/` waits for `vendor.post_boot.parsed=1` (the post-boot script has run) and sets `sleep_disabled` back to `N`:

```bash
(cd ksu-modules/m21-deep-idle && zip -q /tmp/m21-deep-idle.zip module.prop service.sh)
adb push /tmp/m21-deep-idle.zip /data/local/tmp/
adb shell su -c '/data/adb/ksud module install /data/local/tmp/m21-deep-idle.zip'   # takes effect after a reboot
```

The same zip can also be installed from the Modules page of KernelSU Manager. To go back to the stock setting, disable or remove the module in the Manager and reboot.

Measured (DSD playback, screen off, USB unplugged, 3 min 40 s per phase, on/off/on): average current 328.7 mA / 340.0 mA / 325.5 mA, about 13 mA (about 4%) less with deep idle on. Most of the power goes to the DAC and headphone amplifier, so the saving is small. With deep idle on, DSD and high-rate PCM played without noise or dropouts; after a reboot the module applied itself and the CPUs entered C3. Suspend and resume, Bluetooth and USB DAC output have not had a long test yet.

## USB DAC mode (KernelSU module)

When the M21 switches to USB DAC mode, the stock `/vendor/etc/init/hw/init.fiio.usb.rc` stops adbd, removes the USB gadget links named `f1` to `f9`, adds UAC2 and enables USB again. The Android USB gadget HAL names its links `function0` and `function1` (MTP and adb), so those stay. Enabling the gadget then has to bind the adb function that was just stopped, which fails (dmesg: `failed to start g1: -19`): the computer sees no device and the M21 keeps showing "waiting for connection".

`service.sh` in `ksu-modules/m21-uac-fix/` checks every 2 seconds: when `sys.usb.config` is `uac2` and USB is not enabled, it removes the leftover `function*` links and enables USB again, once per switch, and writes one system log line (tag `m21_uac_fix`). Install it like the deep idle module:

```bash
(cd ksu-modules/m21-uac-fix && zip -q /tmp/m21-uac-fix.zip module.prop service.sh)
adb push /tmp/m21-uac-fix.zip /data/local/tmp/
adb shell su -c '/data/adb/ksud module install /data/local/tmp/m21-uac-fix.zip'   # takes effect after a reboot
```

Tested: with the module installed, Windows detects the M21 USB audio device, and with patch 0005 (FiiO's changes to the USB audio gadget, see Section 2.5 of the guide) it plays sound. After switching back to normal mode adb does not come back by itself: turn USB debugging off and on again in the developer options.

## License

`patches/` contains modifications to the Linux kernel and, like the kernel itself, is licensed under GPL-2.0-only. When distributing a compiled `Image` or boot.img, you must also provide the corresponding source: the upstream commit plus this project's patches and config. This project does not include FiiO firmware or modules.
