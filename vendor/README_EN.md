# Rebuilding the stock vendor modules from public source

The FiiO M21 FW 1.1.0 ships 311 vendor modules; FW 1.1.1 changes 6 of them, and the rebuilt modules follow 1.1.1 (see "FW 1.1.1"). 275 of the 311 are Qualcomm or upstream-Linux drivers. This directory rebuilds those 275 from public CodeLinaro sources and compares each one with the stock `.ko`. The other 36, FiiO/Quectel private modules without public source, are reconstructed from the stock binaries in `fiio-modules/`.

The regular M21 kernel loads the stock modules unchanged, so it does not need these; the slim kernel needs every one of them (see "Modules for the slim kernel"). The rebuilt modules also fix bugs and boot WARNINGs of the stock ones ([BUGS_EN.md](BUGS_EN.md)). The point is to see:

- which parts of the public source match stock exactly;
- where FiiO/Quectel changed Qualcomm code;
- a verified starting point for any future change to a Qualcomm driver.

Chinese version with full detail: [README.md](README.md)

## Contents

| Path | Contents |
|---|---|
| `SOURCES` | 17 CodeLinaro repositories and their pinned commits (format in the file header) |
| `bengal-m21.config` | Options on top of `gki_defconfig` + `vendor/bengal_GKI.config`; `bengal-m21-slim.config` is what `SLIM=1` adds |
| `modules/*.list` | Module names by origin: 218 in-tree, 57 techpack, 36 FiiO/Quectel (used by `compare-vendor-modules.py --only`) |
| `patches/` | Patches for msm-kernel and the techpacks (see "Sources" and "Results"), and `extract-cert-openssl3.patch` for a host tool |
| `symvers/` | Export CRCs (ABI metadata only) of FiiO/Quectel modules that msm_drm and camera import from |
| `fiio-modules/` | Source of the 36 FiiO/Quectel modules, reconstructed from the stock binaries |
| `module-lists/` | Stock load lists and blocklists |
| `results/` | Comparison and verification results |
| `BUGS_EN.md` | Known bugs and boot WARNINGs of the stock modules, and the fixes |
| `../scripts/fetch-vendor-sources.sh`, `../scripts/build-vendor-modules.sh` | Fetch the sources; build the modules |
| `../scripts/compare-vendor-modules.py` | Compares rebuilt modules with stock |
| `../scripts/module-firmware.py` | Takes the FPGA bitstream and touch firmware from the stock modules at build time (`extract`; not kept in the repo), and checks before packing that the rebuilt modules carry the same data (`check`) |
| `../scripts/mkimg.sh`, `../scripts/cpio-swap.py`, `../scripts/patch-vbmeta.py` | Pack the rebuilt modules into images (the last two are helpers of mkimg.sh) |

## Usage

```bash
scripts/fetch-vendor-sources.sh      # pinned commits from vendor/SOURCES into ~/m21-vendor (VWORK), ~1.5 GB
scripts/build-vendor-modules.sh      # [kernel|techpacks|all]; ~10 min in-tree + ~5 min techpacks on 16 cores
scripts/compare-vendor-modules.py ~/m21-vendor/stock ~/m21-vendor/dist --only vendor/modules/qcom-techpack.list
```

The build needs clang r450784e at `~/toolchains/clang-r450784e` and `patch`; packing (`mkimg.sh`) also needs e2fsprogs, `fakeroot`, `lz4`, and the mkbootimg and avbtool.py main uses. `stock/` is the stock modules from vendor_boot, vendor_dlkm and system_dlkm, merged into one directory.

Safeguards in the build script:

- **Patches**: the content every file should have is computed from the commit pinned in `SOURCES` plus `patches/`, and only files that differ are written. If a checkout has local edits, staged changes or symbolic links on those paths, they are listed and the script stops without writing anything.
- **`TP_ONLY="audio kgsl"`** rebuilds only the named techpacks (the names are on the `tp` lines of the script). After each build the variant and a fingerprint of the inputs are recorded; if any techpack does not match the current sources when dist is assembled, it is listed, the script stops and the existing dist stays as it was.
- **`m21-dist.sha256`** lists the modules of a dist. `mkimg.sh` packs only a dist that matches it exactly, so a module replaced, added or removed by hand is refused.

The compare script checks:

- function symbols and their sizes;
- exports;
- undefined imports;
- `.rodata` strings.

Compiler-generated `.cfi` and `.llvm.N` symbols are ignored.

This comparison does not see data contents such as DAI sample rates or flags in driver structs, so an IDENTICAL module can still have data tables that differ from stock (pinctrl-khaje and msm-stub-rx below are examples). Every named `.data`/`.rodata` object of every module was therefore also compared with stock one by one using `llvm-readelf`; the differences found are fixed, and what remains is listed under "Other limitations".

Verdicts:

- **IDENTICAL**: everything above matches.
- **CLOSE**: at least 95% of functions have the same size, and exports and imports are equal.
- **DIFFERENT**: anything else that was built.
- **MISSING**: present in stock but not built.

## Sources

**msm-kernel**: the base is `KERNEL.PLATFORM.2.0.r12-01500-kernel.0` (5fc62c1db11e, 5.15.41, 2023-03-29, branch `kernel.lnx.5.15.r16-rel`).

- The stock vermagic `5.15.41-gf7d0984aa5e2-dirty` names a non-public FiiO/Quectel commit.
- The tag was chosen by building candidate tags and counting identical in-tree modules (206/218).
- `patches/kernel_platform/msm-kernel/` holds 6 upstream commits stock carries beyond the tag (gcc-khaje SDCC floor ops, 4 WALT commits, f4a82a39 dwc3 core as syscore device), 10 FiiO/Quectel changes reconstructed from the stock modules (0007–0016), the Quectel headers camera needs (0017), a WALT fix that removes a boot WARNING (0018, see BUGS_EN.md), and the FW 1.1.1 dwc3 and USB audio offload changes (0019–0020).

**Techpacks** come from manifest `AU_LINUX_ANDROID_LA.VENDOR.13.2.0.R1.11.00.00.925.127`.

- Projects that manifest does not list (audio, graphics, display, camera, video) use the newest commit before 2023-02-01 on the branch named in `SOURCES`.
- qcacld-3.0 and qca-wifi-host-cmn: stock reports version `2.0.9.15N`, which is "Release 2.0.9.15N" (cabc600, 2023-01-17) on `wlan-cld3.driver.lnx.2.0.9.r1-rel`; cmn is the last commit before it on `wlan-cmn.driver.lnx.2.0.9.r1-rel` (509b149).
- graphics is pinned to `aa5e1f9` (2023-01-16), chosen by scoring the branch history on symbols stock has and lacks.
- `patches/vendor/qcom/opensource/<techpack>/` reverts upstream commits stock lacks, cherry-picks ones it has (original authors kept), and adds the reconstructed FiiO changes; graphics-kernel 0003 and securemsm-kernel 0002 fix a WARNING at boot and one on suspend (see BUGS_EN.md).

**Build-host adjustments** (none change module code):

- `bengal-m21.config` adds `CONFIG_FPGA=m` and turns off module signing and `TRIM_UNUSED_KSYMS`.
- `DEBUG_INFO_BTF` must stay on. `DEBUG_INFO_BTF_MODULES` adds `btf_data`/`btf_data_size` to `struct module`. Without them about 8,800 KMI CRCs change, including `module_layout`, and the modules no longer load on the M21 kernel.
- pahole ≥1.22 emits BTF kinds that 5.15.41's `resolve_btfids` cannot load. The script wraps pahole with `--skip_encoding_btf_enum64 --skip_encoding_btf_decl_tag --skip_encoding_btf_type_tag`.
- `KCFLAGS=-D__ANDROID_COMMON_KERNEL__`, as in Qualcomm's `build.config.common`.
- Techpack Kbuild files are re-indented and their bare `export` lines dropped, so GNU make 4.4 can parse them.
- `mmrm_test_module` is not built because its source is not public.
- qcacld is built with `TARGET_BUILD_VARIANT=user` and `WLAN_CTRL_NAME=wlan`, like stock: the user build drops crash inject, pktlog and TX descriptor dup detection, and `WLAN_CTRL_NAME` adds the `qcwlanstate` char device the framework uses to switch Wi-Fi on and off.
- msm_drm imports `fiio_device_register` and `fiio_device_get_data_by_name` from the FiiO private module `fiio_primary_modules`, plus `fiio_device_unregister`, `ts_core_vaild_tp_is` and `ts_core_gesture_wakeup`, added by the bug fixes (stock msm_drm does not import them; the last two exist only in the rebuilt `fiio_primary_modules`, so the CRCs are the rebuild's). `symvers/fiio-private.symvers` holds their export CRCs (ABI metadata only) and is passed in `KBUILD_EXTRA_SYMBOLS`, so msm_drm records the same CRCs as `fiio_primary_modules`. camera likewise resolves its gpiolib-quectel and quectel_cci_driver imports through `symvers/quectel.symvers`.
- The `techpacks` step ends by building `fiio-modules`, rewritten from Ghidra decompilation and the stock DWARF: 36 modules in one Kbuild pass (shared headers in `include/fiio/`), so the others resolve their imports from `fiio_primary_modules` directly. Per-module bases and results are under [Limitations](#limitations).
- The export CRCs of the reconstructed modules match stock (46 in `fiio_primary_modules`, 8 in fiio_config, 4 in fiio_underlay_modules, 2 in aw35615_whole, and one each in fiio_sw_hold, cw221X_fuel_gauge, aw95016 and quectel_cci_test), with these exceptions: gw-fpga `fpga_ctrl_power_by_mode` (8 of 9 match; the stock fpga_audio_interface imports it, so the rebuilt gw-fpga cannot be mixed with the stock fpga_audio_interface); gpiolib-quectel (9 of 11: `quectel_get_named_gpio` and `quectel_gpio_register_dev` expand `struct device_node`, which the stock kernel apparently defines differently); quectel_cci_driver (2 of 9: the other 7 carry camera types from a private Quectel header that cannot be recovered from the binary, so the rebuilt Quectel modules cannot be mixed with the stock camera.ko). q_check_kernel_client reproduces stock, where genksyms produced no CRC for `quectel_kernel_model_check`. genksyms CRCs depend on which headers each .c includes, so the `#include` lists were tuned against the stock CRCs (for example `dac_dai.h` uses `sound/asound.h`, not `sound/pcm.h`).

## Results

| Set | Modules | IDENTICAL | CLOSE | DIFFERENT | MISSING |
|---|---:|---:|---:|---:|---:|
| msm-kernel in-tree | 218 | 216 | 2 | 0 | 0 |
| techpacks | 57 | 50 | 5 | 1 | 1 |
| Qualcomm total | 275 | 266 (97%) | 7 | 1 | 1 |
| FiiO/Quectel reverse-engineered (`fiio-modules/`) | 36 | 25 | 7 | 4 | 0 |

**In-tree FiiO/Quectel changes, reconstructed** (patches 0007–0016):

| Module | Change | Rebuilt |
|---|---|---|
| phy_msm_snps_hs | sysfs `ctrl` for PHY tuning overrides; 1000 mA vbus draw | IDENTICAL |
| socinfo | `quec_get_image_*_version` field parsing | CLOSE (one function schedules differently) |
| sdhci_msm | `MMC_CAP_AGGRESSIVE_PM` only for mmc0 | IDENTICAL |
| msm_geni_serial | 115200 baud on every UART except ttyHS0 | IDENTICAL |
| qpnp_power_on | always log key events | IDENTICAL |
| pinctrl_spmi_gpio | 100 ms delay at end of probe | IDENTICAL |
| pinctrl_khaje | No reserved GPIOs (the source reserves 0–3 and 14–17, which the M21 uses); qup0 keeps only gpio0/1; the cam_mclk, cci_i2c, pbs4, pbs5, adsp_ext and dac_calib21 group lists are empty | IDENTICAL (.text/.rodata/.data byte for byte) |
| qcom_spmi_adc5 | PM6125 AMUX1/AMUX3 voltage channels | IDENTICAL |
| snd_usb_audio_qmi | 480-frame × 8 periods; set altsetting before endpoint setup | IDENTICAL |
| dwc3_msm | on suspend, `disable_irq()` the power event irq right after `disable_irq_nosync()` | IDENTICAL |

The other two CLOSE modules: socinfo (error branches of `quec_get_image_version` laid out in a different order, same logic) and slimbus (all functions identical, only string merging differs).

**Techpack changes, reconstructed** (`patches/vendor/qcom/opensource/`), from Ghidra decompilation of the stock modules (which carry DWARF) checked against disassembly and strings:

| Techpack | Patches | Rebuilt |
|---|---|---|
| audio-kernel | revert 82ba6ff (snd card standby state) and 92a2717 (ion free lock); FiiO: on an APM close-all timeout, drop the fd list with `msm_audio_ion_free_fd_data()` instead of unmapping buffers the ADSP may still use; bengal machine driver routing (PRI MI2S RX to `fiio_codec`, SoC-driven I2S clocks and MCLK_2 with `qcom,mi2s-master`, `qcom,wcd-disabled`, external speaker GPIO and `Ext_Spk_Switch`); `msm-stub-rx` playback takes 8–768 kHz and DSD_U16_LE/DSD_U32_LE (the public source stops at 48 kHz, so the PRI MI2S RX link to the DAC refuses 96 kHz and up) | all 26 IDENTICAL |
| securemsm-kernel | revert b5f2395 (qseecom 32-bit compat); plus 0002: without bus scaling, suspend and resume leave its timer and work alone, which removes a WARNING on suspend (not in stock, see item 14 of BUGS_EN.md) | all IDENTICAL (compared before 0002; with it qseecom_dlkm is CLOSE, only the suspend and resume functions differ) |
| graphics-kernel | upstream 4d87657 (deferred_destroy NULL fix), revert 085a050; plus 0003: a stateless device link that removes a boot WARNING (not in stock, see BUGS_EN.md) | msm_kgsl CLOSE (CFI jump-table numbering only; compared before 0003) |
| qcacld-3.0 | upstream 5a1d5c8 (ignore CSA to an invalid channel) and f0b7c74 (11BE AP connect fix); FiiO/Quectel: stop the RSO stop timer only on HO_FAILED or a successful RSO_STATUS (notif_params 0), with a log; log notif_params in roam events; a roam start in ROAMING_IN_PROG is not an error; `read_mac_addr_from_mac_file` defaults to 1 (MAC address from the mac file) | qca_cld3_wlan CLOSE (CFI jump-table numbering only) |
| display-drivers | revert 5d6cec2 (stock keeps these error logs), revert a551760 (stock's rotator does not set `DMA_ATTR_SKIP_CPU_SYNC`); FiiO: in-cell touch reset `qcom,platform-tp-reset-gpio`, keep reset/disp_en on at power off during gesture wake-up, look up the touch driver's `ts module` data through `fiio_device_register` | msm_drm CLOSE (all function sizes match; only the numbering of LTO-renamed static functions differs) |
| bt-kernel | FiiO: btfm_slim gets back the empty `btfm_slim_get_hwep_details` that stock has and the public source lacks | bt_fm_slim IDENTICAL |
| camera-kernel | Quectel: a built-in aw95016 GPIO expander driver (compatible `awinic,aw95016_ex1`, debugfs `aw95016_ex1`, exports `extern_gpio_config_ex1`), a `cci-register` platform driver (`quectel,cci-register-to-kernel`, registers the CCI io functions with quectel_cci_driver), and the `quec-gpio-custom1`/`enable-quectel-gpio-custom1` sensor GPIO driven through gpiolib-quectel. Rebuilt from the stock DWARF (structs and line numbers) and decompilation; msm-kernel `0017` adds the 3 Quectel headers, and `symvers/quectel.symvers` resolves the `quectel_*` imports | camera DIFFERENT (1196/1240), see below |

What still differs in camera: 11 cam_mem_mgr/cam_smmu functions come from a different camera-kernel version (stock is newer: it imports `dma_buf_get_flags`, while the rebuild also imports `_find_first_bit` and `_find_next_bit`), and 3 functions (`aw95016_gpio_test_store`, `i2c_write_multi_byte`, `cam_soc_util_get_dt_properties`) differ only in compiler scheduling. 70 of its 71 export CRCs match; the odd one, `cam_smmu_map_user_iova`, also comes from the version difference, and no stock module imports it.

Each remaining CLOSE module was checked by disassembly:

- ipam, msm_kgsl, qca_cld3_wlan: only the numbers in CFI jump-table names (`name.NNNN_jt`) differ; all sizes match.
- rmnet_core: all function sizes match; the count comes from how the compare tool handles same-name static functions.
- msm_drm: all function sizes match; only the numbers of LTO-renamed static functions such as `_copy_from_user` and `readl` differ (for example `.7118` vs `.7119`).

**CRC and load-order check** (`results/crc-verify.txt`): the 310 rebuilt modules (274 Qualcomm + 36 reconstructed FiiO) were swapped into the full stock partition trees (487 files) and checked with `scripts/verify-all-modules.py` against the 5.15.220-m21 `vmlinux.symvers` (the 5.15.223 KMI is identical; 5.15.227 removes 2 exports and changes 73 CRCs, none of which any module uses).

- Stock passes.
- With the rebuilt modules there are **0 CRC mismatches** (23,088 kernel and 2,437 inter-module references resolved; no import lacks a version record). The rebuilt aw95016 records the rebuilt gpiolib-quectel CRCs.
- Load order has no errors.

This is a static ABI and metadata check. It does not test probing or behaviour on hardware.

### Limitations

The 36 FiiO/Quectel private modules have no public source; all were rewritten from Ghidra decompilation and the stock DWARF (the 4 Quectel modules have no DWARF, so they were rewritten from decompilation and disassembly only, with structs and headers taken from the stock camera.ko DWARF). Results below; the figures in parentheses are matching functions / total functions. Unless noted, exports, imports and strings match stock. These results (and the files in `results/`) are from before the [BUGS_EN.md](BUGS_EN.md) fixes, when the reconstruction behaved like stock; after them the functions they touch differ in size; `fiio_primary_modules` also exports `fiio_device_attribute_attach`/`_detach`, `fiio_device_load_all` and 5 `ts_core_*` functions (see item 13 of BUGS_EN.md), and msm_drm also imports `fiio_device_unregister`, `ts_core_vaild_tp_is` and `ts_core_gesture_wakeup`.

#### IDENTICAL (25)

| Module | Notes |
|---|---|
| fiio_primary_modules | Shared module: device/sysfs attribute registration, notifiers, I2C/regmap wrappers, DAC and touch selection helpers |
| fiio_adc_debug_module, fiio_gpio_debug_module, fiio_uart_debug_module, spi_test_driver | Debug/test modules. The stock spi_test_driver module info reuses the AD7280A driver's author and description, kept as is |
| extcon-quec, fiio_snd_soc_dummy_dai, fiio_gpio_key, fiio_sw_hold, fiio_externel_key, lcd_id, ts_core, fiio_wakeup, led, fiio_underlay_modules, fiio_config | fiio_externel_key is for the external key accessory; fiio_config records settings in the fiioconfig partition |
| fpga_interface, fpga_audio_interface, cs43198, fiio_headset_jack, anolog_board_m21 | Audio chain; anolog_board_m21 is the analog audio board |
| gpiolib-quectel | One gpio number space for GPIO expanders, debugfs `quectel-gpio` |
| quectel_cci_driver | camera.ko registers its CCI io functions here for other drivers |
| quectel_cci_test | debugfs tests for CCI and the aw95016 gpios |
| q_check_kernel_client | Sends AT commands to the modem service on 127.0.0.1:9083 and checks the NV data hash or a check code |

#### CLOSE (7)

| Module | Based on | Difference |
|---|---|---|
| gw-fpga | — | Gowin FPGA loader; same logic, only branch layout or register allocation in a few functions |
| dac_core_module (65/67) | — | Same as above |
| cw221X_fuel_gauge (21/22) | — | Fuel gauge; the exported `extern_get_cap` CRC matches |
| fiio-charger-manager (51/53) | — | Struct offsets shift by 8 (see the power_supply headers below) |
| aw95016 (46/48) | DWARF of the aw95016.c copy inside the stock camera.ko | Awinic 16-pin I2C GPIO expander; the two chips (chip_index 2 is ex2, the other ex3) register their pins with gpiolib-quectel, debugfs `aw95016_ex2`/`aw95016_ex3`. Only two debugfs test functions allocate registers differently; `extern_gpio_config` CRC matches |
| fusb302 (29/30) | Rockchip `drivers/mfd/fusb302.c` at f6c3b58 (Dec 2020, before sink-cap support; its line numbers match the stock DWARF) | Only the heavily inlined `fusb302_work_func`: same calls, mostly register allocation; the PD sink request code also differs but never runs, because the driver does not start PD after attaching as UFP |
| goodix_gt9xx_ts (76/78) | Goodix gt9xx_driver_android V2.8.1 (gt9xx_update.c and goodix_tool.c match upstream line for line) | Only register allocation in `gtp_get_fw_info` (8 bytes) |

#### DIFFERENT (4)

| Module | Based on | Difference |
|---|---|---|
| sgm41510_charger (31/33) | — | Charger IC; only `sgm41510_power_supply_init` and `sgm41510_usb_supply_init` differ, because of the power_supply header difference below |
| power_board_m21 (35/37) | — | Power board; only `power_board_compensated_battery_temperature` (the battery temperature compensation code is not fully reconstructed) and `power_board_uac_charging_disabled` (one instruction: stock does not merge two identical printk calls) differ |
| hynitron_touch (196/220) | Public Hynitron driver V2.21, brought up to the stock V2.25 20260320; cst840u and cst76xx rewritten from cst66xx, cst923xx from cst92xx plus the 93xx page writes and chip table | Mostly register and stack allocation and inlining (the cst8xxT `set_workmode` is inlined into init/resum); the loop unrolling in the cst840u/cst76xx `set_workmode` now matches |
| aw35615_whole (279/342) | Awinic AW35615 Linux driver v1.7.4 (GPL-2.0, Awinic's port of the onsemi FUSB30x PD stack), taken back to the stock V1.1.0 | Mostly inlining (stock inlines the timer helpers and others into their callers) and register allocation, about 900 bytes; the string differences the compare tool reports are jump-table bytes in .rodata. The 2 export CRCs match |

#### Main FiiO changes

- **fusb302**: register access through `fiio_regmap_*`, no VBUS_EN extcon, a `charger_protocol_qti module` (power role, VBUS state, cc-only mode switch), VBUS kept across role switches (`preserve_vbus`), plug/OTG events sent through notifiers, a sysfs `cc_state`, and no PD sink negotiation after attaching as UFP (it only clears `work_continue`; the PD code is still there, and FiiO fixes the PD request at 5V/3A anyway).
- **goodix_gt9xx_ts**: ts_core registration (`try_to_ping`, probe deferral on failure), 6 keys, `inversion-x`, `goodix,cfg-data-bk%d`/`goodix,cfg-data%d` chosen by the version id, touches dropped while the hold switch is on, a sysfs `gt9xx_gesture_enable`, and suspend/resume called by ts_core (no PM ops).
- **hynitron_touch**: cst36xxes, cst8xxT, the core, sysfs (`hynselftest`) and gestures corrected to stock (the gesture key table ends with an extra `KEY_F11`). `MODULE_IMPORT_NS(VFS_internal_...)` is needed for the namespaced `kernel_read` of ACK 5.15; the stock module does not have it. Patch 0002 on main removes that namespace; the import is kept so the module also loads on an unmodified ACK.
- **aw35615_whole**: the v1.7.4 extended messages (battery cap/status, manufacturer info, sink cap ext, revision, source info), the VBUS-only mode, the NULL checks in the timers and DPM getters and the extra logs are removed; the stock oscillator trim `ProtocolTrimOscFun`, the 121-entry PE state name table and the exported `aw_request_pr_swap`/`aw_request_dr_swap` are added. Port, PortConfig and the other structs follow the stock DWARF; the Type-C and PD state machines follow the decompilation.
- **Fixes from the data comparison**: fiio_snd_soc_dummy_dai allows up to 768 kHz and the DSD formats; power_board_m21 sets `is_had_dmode` to true (without it the charger manager ignores desktop mode entirely); the ts_core platform driver sets `suppress_bind_attrs`. These change data only, so the function comparison is unchanged.

#### Other limitations

- **power_supply headers**: the stock kernel inserts `POWER_SUPPLY_PROP_CHARGING_ENABLED` at 68 in `enum power_supply_property`, so every later value is GKI + 1; `include/fiio/fiio_power_supply.h` uses the stock numbering. The stock `struct power_supply_config` (0x30) and `struct power_supply_desc` (0x60) have no `ANDROID_KABI_RESERVE`, while the GKI ones are 8 bytes larger, so charger-manager fields after 0x478 shift by 8 and `fiio_charger_manager_probe` is 12 bytes larger. That comes from the kernel headers and cannot be fixed in the module.
- **Remaining data differences**: the power_supply_desc size (the header difference above); qca_cld3_wlan's `wlan_hdd_wifi_config_policy` has 82 entries in stock and 87 in the rebuild, and the `SET_WIFI_CONFIGURATION`/`GET_WIFI_CONFIGURATION` commands that use it (subcmd 74, 75) have `maxattr` 81 vs 86 (the rebuild's `qca_vendor.h` has more attributes, so it only accepts 5 more config attributes). In hynitron_touch, the same-named static tables of different chip files (`fw_module`, `hyn_xx_fw`) only swap compiler numbering; their contents match.
- **Firmware not included**: the gw-fpga FPGA bitstream and the hynitron_touch firmware are not in this repo. `scripts/module-firmware.py` copies them at build time from the stock modules into generated headers; without the stock modules they build with all-zero data (good for comparison only; `mkimg.sh` refuses to pack them).
- **Quectel export CRCs** (camera.ko imports these symbols, so the rebuilt Quectel modules cannot be mixed with the stock camera.ko; the rebuilt camera.ko records the rebuilt CRCs, so swap them together):

  | Module | Match | Notes |
  |---|---|---|
  | q_check_kernel_client | — | The stock genksyms recorded no CRC for `quectel_kernel_model_check` (its `__crc_` is an undefined weak symbol); the rebuild reproduces this with `#ifndef __GENKSYMS__` |
  | gpiolib-quectel | 9/11 | `unsigned` gpio parameters, `irq_func` is `void (*)(unsigned, void *)`. `quectel_get_named_gpio` and `quectel_gpio_register_dev` differ; both expand `struct device_node`, where the stock kernel probably differs from GKI |
  | quectel_cci_driver | 2/9 | `quectel_cci_load_result`, and `quectel_cci_register_subdev` with `typedef int (*subdev_probe)(void *)`. The other 7 use camera types that the stock Quectel header seems to define itself, and those cannot be recovered from the binary |
  | quectel_cci_test | 1/1 | `quectel_cci_test_func` |


## Module load lists and blocklists

`module-lists/` holds the stock FW 1.1.0 load lists (identical in 1.1.1) and blocklists (text lists only, no modules). The vendor_dlkm and system_dlkm ones were copied from an M21; the vendor_boot ones come from the vendor_boot ramdisk in the firmware.

| File | Contents | Purpose |
|---|---|---|
| `vendor_boot/modules.load` | 87 lines, 84 modules | loaded in order by first-stage init; any failure stops the boot |
| `vendor_boot/modules.load.recovery` | 261 lines, 257 modules | used instead when booting into recovery |
| `vendor_boot/modules.blocklist` | 60 entries, 59 modules | identical to the vendor_dlkm blocklist |
| `vendor_dlkm/modules.load` | 260 lines, 227 modules | loaded in the second stage by `vendor_modprobe.sh`; the first one (`msm_sysstats.ko`) must succeed, the rest load in parallel |
| `vendor_dlkm/modules.blocklist` | 60 entries, 59 modules | filters the load list first |
| `vendor_dlkm/system_dlkm.modules.blocklist` | 0 entries | only the license header |
| `system_dlkm/modules.load` | 2 lines | zsmalloc and zram, loaded by `system_dlkm_modprobe.sh` |

The load sequence is described in section 2.2 of [../docs/M21-Kernel-Guide_EN.md](../docs/M21-Kernel-Guide_EN.md).

- **Blocklist**: of the 59 modules, only `mmrm_test_module` exists on the M21 (line 243 of the vendor_dlkm `modules.load`), so although it is on the load list it is never loaded at boot. The other 58 (generic GKI modules such as tuners, CAN, vsock, lkdtm and torture tests) are on none of the three partitions. `dummy_hcd` is listed twice.
- **Duplicate lines**: in vendor_boot, `qcom_cpufreq_hw`, `qrng_dlkm` and `qseecom_dlkm` are listed twice; vendor_dlkm has 33 duplicate lines, mostly audio modules (`q6_dlkm`, `machine_dlkm` and others). `qrng_dlkm` and `qseecom_dlkm` are on both partitions' lists. Booting is not affected: a module that is already loaded is not loaded again.
- **Not on the vendor_boot lists**: `tz_log_dlkm.ko` in vendor_boot is on neither vendor_boot list; the vendor_dlkm copy is loaded from the vendor_dlkm `modules.load` (lines 196 and 245).
- **The rebuilt modules use the same lists**: their file names match stock, so the lists need no change when they are swapped in; the vendor_dlkm lists written to the M21 are byte-identical to stock.
- **When upgrading the kernel**: `mmrm_test_module` has no source and will not load once the KMI changes, but it is blocklisted anyway, so booting is unaffected. What matters is that no module on the vendor_boot list fails, and that the first module on the vendor_dlkm list loads.

## FW 1.1.1

305 of the 311 vendor modules in FW 1.1.1 are the same as in 1.1.0 in what `scripts/compare-vendor-modules.py` checks (function names and sizes, exports, imports, strings); the files themselves are not byte-identical (at least the kernel version string in vermagic differs, e.g. `gf7d0984aa5e2` vs `g41a5566ef7b6`). The load lists and blocklists are the same in both. The 6 that changed are reconstructed here from the 1.1.1 stock modules, so the rebuilt set now matches FW 1.1.1. The other figures under "Results" are still the 1.1.0 comparison (the other 305 modules are the same in both).

| Module | Change in 1.1.1 | Reconstructed in | vs stock 1.1.1 |
|---|---|---|---|
| dwc3_msm | In USB device mode, when the gadget has UAC2 (M21 as a USB DAC), the IRQ thread stays SCHED_FIFO instead of dropping to SCHED_NORMAL | `patches/kernel_platform/msm-kernel/0019` | IDENTICAL |
| snd_usb_audio_qmi | A module-wide mutex covers USB connect/disconnect, QMI stream requests and the disconnect paths; a card being disconnected refuses new streams; a stream disable checks that the interface is still set up; `enable_audio_stream()` closes the endpoints and drops the autosuspend reference on errors | `patches/kernel_platform/msm-kernel/0020` | 36/40: register allocation only, and stock does not inline `kref_get` and `set_bit` |
| fiio-charger-manager | `send_charge_type_store` records the plug state before sending `USB_PLUG=ON`, so the event is not sent twice | `fiio-modules/power/` | 50/53: `send_charge_type_store` matches; the rest as in 1.1.0 (header offsets, BUGS_EN.md fixes) |
| fiio_gpio_key | Three more key-event log lines | `fiio-modules/input/keyboard/` | 8/9: only remove, which carries a BUGS_EN.md fix |
| goodix_gt9xx_ts | I2C, doze and gesture errors are rate-limited and say more; suspend/resume check the irq wake return value | `fiio-modules/input/touchscreen/goodix_gt9xx_v281_fiio/` | 71/78: BUGS_EN.md fixes plus the known `gtp_get_fw_info` difference |
| hynitron_touch | Registers for the HOLD switch (`notifier_sw_hold`): while held, all touches and keys are released and touch reports are dropped; suspend releases touches under the report lock | `fiio-modules/input/touchscreen/hynitron_cst/` | 196/221 (196/220 in 1.1.0): the rest as in 1.1.0, plus the fixes of BUGS_EN.md item 13 |

Full results: `results/fw-1.1.1.txt`. The 1.1.1 kernel also changes FiiO's own USB audio gadget code (`u_audio_iso_complete`), which ACK does not have; see section 2.4 of the guide on main.

## Modules for the slim kernel

main's slim variant (`VARIANT=slim scripts/build.sh`, see main's README) changes the CRCs of about 9,800 KMI symbols, so no stock module loads and every one must be replaced with a rebuilt one:

```bash
SLIM=1 scripts/build-vendor-modules.sh     # outputs to ~/m21-vendor/{out,dist}-slim
```

- `SLIM=1` also merges `vendor/bengal-m21-slim.config` after `bengal-m21.config`. The file is generated: the difference between main's regular and slim `.config` (150 options turned off), plus `CONFIG_LRU_GEN_ENABLED=y`. Regenerate it whenever the fragment changes; the command is in its header.
- camera.ko uses `vendor/symvers/quectel-slim.symvers`: the two gpiolib-quectel export CRCs change with the KMI.
- `zram.ko` and `zsmalloc.ko` in system_dlkm are GKI modules; `mkimg.sh` takes them from main's slim build (`KOUT`), so build them in main's repo directory before packing (clang must be in `PATH`; without `BRANCH` and `KMI_GENERATION` the release string lacks `-android13-8`):

  ```bash
  . ./UPSTREAM
  make -C ~/kernel-common O=~/out-m21-slim ARCH=arm64 LLVM=1 BRANCH=$UPSTREAM_BRANCH KMI_GENERATION=$KMI_GENERATION -j$(nproc) modules
  ```

- `mmrm_test_module` has no source and cannot be rebuilt; it is blocklisted, so booting is unaffected.
- `SLIM=1 scripts/mkimg.sh` packs five images into `~/m21-vendor/images-slim`, after checking them with `verify-all-modules.py` against the slim `vmlinux.symvers`:
  - vendor_dlkm, system_dlkm, vendor_boot: stock content with the modules replaced by rebuilt copies stripped of debug info.
  - vbmeta: stock vbmeta with the descriptors of those three partitions replaced. This leaves the signature stale, so only an unlocked bootloader accepts it.
  - boot: packed from the slim Image.

  The images are based on the firmware `FW` points to (for example `FW=~/m21-fw-1.1.1`). With `KOUT` set to the slim + KernelSU build (`~/out-m21-slim-ksu`), boot is that kernel; KernelSU changes no CRC, so the modules are the same.

  Sizes, salts, UUIDs, SELinux labels and mkbootimg arguments are read from the stock images at run time; no firmware content is kept in the repo. The script writes nothing to the device; flash all five images together in fastbootd (`adb reboot fastboot`).

  Without `SLIM=1`, `scripts/mkimg.sh` packs the modules in `~/m21-vendor/dist` for the regular kernel and writes only vendor_dlkm, vendor_boot and vbmeta to `~/m21-vendor/images`. system_dlkm and boot stay as they are (stock system_dlkm, boot from main); use it to put the fixed modules on the device (see [BUGS_EN.md](BUGS_EN.md)).

## Tests on the device

| Date | Kernel | Modules | Result |
|---|---|---|---|
| 2026-12-03 | slim | rebuilt for slim | 310 modules load; Wi-Fi, Bluetooth, USB, audio, touch and the media keys work |
| 2026-12-04 | 5.15.223, regular and slim | with the boot WARNING fixes (`1c4878d`) | 0 boot WARNINGs; DSD playback in FiiO Music and waking after screen-off also work |
| 2026-12-05 | slim + built-in KernelSU (only boot replaced) | same | 310 modules load, 0 boot WARNINGs, everything works |
| 2026-12-12, 12-24 | 5.15.223, slim + built-in KernelSU | rebuilt FW 1.1.1 modules | USB DAC mode plays from Windows and switches sample rates; an external USB DAC (FiiO KA15) plays |
| 2026-12-26 | 5.15.227, slim + built-in KernelSU | FW 1.1.1 modules rebuilt for 5.15.227 (with the fixes up to `595baaf`) | 310 modules load, 0 boot WARNINGs; touch, keys, HOLD, headphone output (including DSD), USB DAC mode, Bluetooth, Wi-Fi, charging and waking after screen-off work. Deep suspend works, but each suspend logs one WARNING from `qseecom_dlkm` (item 14 of [BUGS_EN.md](BUGS_EN.md)); with the fixed module, flashed the same day, 25 suspends log 0 WARNINGs |

Every module written except `mmrm_test_module` was a rebuilt one (259 in vendor_boot, 226 in vendor_dlkm). The earlier tests (replacing modules batch by batch, unloading at runtime, the bug fixes) and how they were done are in [BUGS_EN.md](BUGS_EN.md).

**Not tested yet**: hynitron touch, HOLD locking included (the test unit uses goodix); charge-type switching; unloading modules since the fixes of BUGS_EN.md item 13. The M21 has no camera, so camera.ko was only checked to load.

The FiiO changes are rewritten from decompilation. Back up the stock partitions before writing any of these to a device; you do so at your own risk.
