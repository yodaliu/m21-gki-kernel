# FiiO M21 GKI kernel

A custom kernel for the FiiO M21 (Snapdragon 680 / SM6225, FW 1.1.0, Android 13), built from Google's Android Common Kernel `android13-5.15`. It loads all of the stock vendor modules unmodified.

The kernel can directly replace the stock boot partition. For complete build instructions and the debugging record, see [docs/M21-Kernel-Guide_EN.md](docs/M21-Kernel-Guide_EN.md).

## Contents

| Path | Description |
|---|---|
| `UPSTREAM` | Upstream URL, branch, commit, version, KMI generation, `LOCALVERSION`, and the built-in KernelSU version |
| `patches/` | Patches applied to the upstream commit (`git format-patch` format; 0004 is the optional KernelSU hook, see "Built-in KernelSU") |
| `config/m21.config` | Complete kernel config: the stock config with `CONFIG_I2C_GPIO=y` added and `MODULE_SIG` and `TRIM_UNUSED_KSYMS` disabled |
| `config/m21-slim.fragment` | Optional slim settings applied on top of `m21.config` (see "Slim variant") |
| `kmi/vmlinux.symvers` | KMI reference: every build is compared against it; neither CRCs nor namespaces may change |
| `kmi/vmlinux-slim.symvers` | KMI reference for the slim variant |
| `scripts/build.sh` | Checks the environment, applies patches, builds `Image`, and runs the KMI comparison |
| `scripts/pack.sh` | Packages boot.img using the stock parameters (header v4 with an AVB footer) |
| `scripts/prepare-stock-modules.sh` | Extracts modules from vendor_boot, vendor_dlkm, and system_dlkm in the stock firmware |
| `scripts/verify-all-modules.py` | Verifies compatibility of all stock modules offline (CRCs, unresolved symbols, duplicate exports, namespaces, and load order) |
| `scripts/test_verify_all_modules.py` | Unit tests for `verify-all-modules.py` (`cd scripts && python3 -m unittest test_verify_all_modules`, 94 tests) |
| `.github/workflows/build.yml` | GitHub Actions: builds the four combinations automatically and runs the KMI check (see "Build") |
| `scripts/check-upstream.sh` | Checks whether ACK or KernelSU has a version newer than `UPSTREAM` (run weekly by `.github/workflows/upstream-check.yml`) |
| `scripts/update-upstream.sh` | Rebases the patches onto a new upstream tag or commit and updates `UPSTREAM`, `patches/`, and the config |
| `vendor/`, `scripts/{fetch,build,compare}-vendor-*`, `scripts/mkimg.sh` | Rebuilds the Qualcomm vendor modules (msm-kernel in-tree + techpacks) from public CodeLinaro sources and compares them with stock: 266 of 275 are identical; all 36 FiiO/Quectel private modules are also reconstructed from the stock binaries (see [vendor/README_EN.md](vendor/README_EN.md)) |
| `ksu-modules/m21-deep-idle/` | Optional KernelSU module: turns CPU deep idle, which the stock firmware disables, back on (see "CPU deep idle") |

## Requirements

- Linux or WSL2 with `git make bc bison flex perl python3 openssl-devel elfutils-libelf-devel dwarves cpio lz4 kmod` installed.
- AOSP prebuilt clang **r450784e** in `~/toolchains/clang-r450784e` (see Section 3 of the guide for download instructions).
- AOSP [mkbootimg](https://android.googlesource.com/platform/system/tools/mkbootimg) and [avbtool.py](https://android.googlesource.com/platform/external/avb), under `~/tools/` by default.
- The stock FW 1.1.0 `payload.bin` and the images extracted from it, placed in `~/m21-fw/` (see Section 4 of the guide). These are needed only for module verification.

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

## Tracking Upstream

Following the release branches is recommended (in 2026 there was one per quarter: `android13-5.15-2026-03`, `-06`, `-09`, `-12`, none with a matching tag). `scripts/check-upstream.sh` lists release branches newer than `UPSTREAM_REF`, new commits on the current branch, and new KernelSU tags, and exits 1 when there is an update; `.github/workflows/upstream-check.yml` runs it every Monday, and a run with an update fails, so GitHub e-mails the repository owner (scheduled runs use the default branch only, and GitHub pauses them after 60 days without repository activity). The kernel.org 5.15 LTS ended with 5.15.227 (2026-12-01); ACK merges and maintains it from here on, so do not merge LTS releases yourself, as that can change the KMI.

For example, when `android13-5.15-2027-03` appears:

```bash
scripts/update-upstream.sh android13-5.15-2027-03
#   exit 0: done; exit 2: config changed, review config/m21.config.new; exit 1: patch conflict or KMI generation changed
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
- The source tree must be clean with all changes committed when building, so the version string is `5.15.223-m21-android13-8-g<commit>`, without `-dirty`.

## Slim variant

`VARIANT=slim scripts/build.sh` applies `config/m21-slim.fragment` on top of `m21.config`:

- Turns off features the M21 does not use: HiSilicon/Allwinner platforms, KVM and virtio/vhost/vsock, TIPC, IEEE 802.15.4/6LoWPAN, CAN, WireGuard, NFC, `IKHEADERS`, `DEBUG_INFO_BTF`. `Image` shrinks from 46.4 MB to 36.4 MB.
- A second round (2026-12-05) turns off hardware the M21 does not have: other SoCs' PCIe/UART, the ARM reference PL011/PL030/PL031/SCPI, PCI UFS/DWC3/EHCI, the PS/2 keyboard, USB network adapters and webcams, IR receivers, specialty HID devices (Nintendo, Steam, Wiimote, Wacom and others) and Broadcom Bluetooth. `Image` shrinks further to 35.4 MB. This round changes no CRC (`crc_diff=0`) and no module uses the 108 exports it removes, so the rebuilt modules need no rebuild. `HID_PLAYSTATION`, `HID_SONY`, `INPUT_JOYSTICK` and `JOYSTICK_XPAD` stay, as the Android 13 FCM (level 7) requires them.
- Enables Multi-Gen LRU at boot (`CONFIG_LRU_GEN_ENABLED=y`).
- Kept on purpose: KASAN, KPROBES, KFENCE (modules import their symbols), and L2TP, PPPOL2TP, PPTP, which the Android 13 FCM requires. Before turning off more options, check the 5.15 kernel requirements in `/system/etc/vintf/compatibility_matrix.7.xml` of the stock system partition, and that no module uses the exports that disappear.

**Stock modules do not load on the slim variant.** Turning off `DEBUG_INFO_BTF` changes `struct module`, and with it the CRCs of about 9,800 KMI symbols. All vendor_boot, vendor_dlkm and system_dlkm modules must be rebuilt with the same options (`vendor-modules` branch, `SLIM=1 scripts/build-vendor-modules.sh`) and flashed with a matching vbmeta. Flashing only boot.img will not boot.

```bash
VARIANT=slim scripts/build.sh        # outputs to ~/out-m21-slim and dist-slim/, KMI checked against kmi/vmlinux-slim.symvers
scripts/pack.sh ~/out-m21-slim/arch/arm64/boot/Image dist-slim/M21-boot-slim.img
```

Tested on the M21 on 2026-12-03 (5.15.223 with all modules rebuilt): 310 modules loaded, no BUG/Oops; Wi-Fi, Bluetooth, USB, audio, touch and the media keys work, and `MemTotal` grows by about 9.4 MB. Second round tested on 2026-12-05 (with KernelSU, only boot replaced): 310 modules load, 0 boot WARNINGs; Wi-Fi, Bluetooth, USB, charging, audio, the keys and touch work.

## Built-in KernelSU

`KSU=1 scripts/build.sh` builds [KernelSU](https://kernelsu.org) into the kernel, so boot.img no longer needs patching with APatch. The KernelSU version is pinned by `KSU_TAG`/`KSU_COMMIT` in `UPSTREAM` (currently v3.3.1). Patch 0004 reads KernelSU's Kconfig only when `drivers/kernelsu` exists; `build.sh` creates that link with `KSU=1` and removes it otherwise, so builds without KernelSU are unaffected. KernelSU uses kprobes only and changes no exported symbol: the KMI check still gives `crc_diff=0`, and it combines with `VARIANT=slim`.

```bash
git clone --filter=blob:none https://github.com/tiann/KernelSU.git ~/KernelSU   # not --depth: the version is the commit count
git -C ~/KernelSU checkout v3.3.1
KSU=1 scripts/build.sh                     # output in ~/out-m21-ksu and dist-ksu/
VARIANT=slim KSU=1 scripts/build.sh        # slim: ~/out-m21-slim-ksu and dist-slim-ksu/
scripts/pack.sh dist-ksu/Image
```

After flashing boot, install the KernelSU Manager of the same version (`KernelSU_v3.3.1_32680-release.apk` from the GitHub release) and grant root to apps in it. The kernel carries the signature hash of the official Manager and accepts only that app. If you used APatch before, `/data/adb/ap` and `/data/adb/apd` stay on the device; they do not affect KernelSU.

Tested on the M21 on 2026-12-05 (slim + KernelSU, with all modules rebuilt, only boot replaced): 0 boot WARNINGs, 310 modules loaded; KernelSU version 32680, the Manager is recognized, and `su` gives `uid=0` (`u:r:ksu:s0`).

## CPU deep idle (KernelSU module)

The stock `/vendor/bin/init.kernel.post_boot-bengal.sh` ends with `configure_performance_parameters`, which sets `/sys/devices/system/cpu/qcom_lpm/parameters/sleep_disabled` to `Y` (comment in the script: disable low power mode). Idle CPUs then only use WFI and never enter C3 or the cluster's deeper states. The `-iot` variant of the script for another SoC, in the same directory, writes `N` at the same place. This is a vendor setting, not the kernel's, so a KernelSU module handles it and no partition is changed.

`service.sh` in `ksu-modules/m21-deep-idle/` waits for `vendor.post_boot.parsed=1` (the post-boot script has run) and sets `sleep_disabled` back to `N`:

```bash
(cd ksu-modules/m21-deep-idle && zip -q /tmp/m21-deep-idle.zip module.prop service.sh)
adb push /tmp/m21-deep-idle.zip /data/local/tmp/
adb shell su -c '/data/adb/ksud module install /data/local/tmp/m21-deep-idle.zip'   # takes effect after a reboot
```

The same zip can also be installed from the Modules page of KernelSU Manager. To go back to the stock setting, disable or remove the module in the Manager and reboot.

Tested on the M21 on 2026-12-07 (DSD playback, screen off, USB unplugged, 3 min 40 s per phase, on/off/on): average current 328.7 mA / 340.0 mA / 325.5 mA, about 13 mA (about 4%) less with deep idle on. Most of the power goes to the DAC and headphone amplifier, so the saving is small. With deep idle on, DSD and high-rate PCM played without noise or dropouts; after a reboot the module applied itself and the CPUs entered C3. Suspend and resume, Bluetooth and USB DAC output have not had a long test yet.

## License

`patches/` contains modifications to the Linux kernel and, like the kernel itself, is licensed under GPL-2.0-only. When distributing a compiled `Image` or boot.img, you must also provide the corresponding source: the upstream commit plus this project's patches and config. This project does not include FiiO firmware or modules.
