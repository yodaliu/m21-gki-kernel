# Known bugs in the stock FiiO modules

Problems found while reconstructing the 36 FiiO/Quectel private modules of FW 1.1.0 (`fiio-modules/`), by comparing the stock binaries and by testing on the device. The reconstruction keeps the stock behaviour on purpose, so every bug here is also in the reconstructed modules. This file only records them; nothing is fixed.

Chinese version: [BUGS.md](BUGS.md)

Most of these only show up when a module is **unloaded at runtime (rmmod)**, which a normal boot never does. The few marked "every boot" happen on every boot.

## How they were found

- Statically: comparing the imports of the stock `.ko` files (a register without the matching unregister, cancel or stop), then checking the decompiled and reconstructed source.
- On the device (M21, kernel 5.15.220-m21): swapping stock modules for the reconstructed ones at runtime and watching dmesg and reboots. The unload helper used for this, `fiio_unload_fixup`, is a debug tool and is not in this repo.

## 1. Notifiers are never unregistered

These modules register on the `fiio_primary_modules` notifier chains with `fiio_register_client()` but do not import `fiio_unregister_client()`. After rmmod the chain still holds a `notifier_block` pointing into freed code, and the next event jumps into it:

dac_core_module, fiio-charger-manager, fiio_gpio_key, fiio_headset_jack, fiio_sw_hold, fpga_audio_interface, fpga_interface, goodix_gt9xx_ts, gw-fpga, power_board_m21, sgm41510_charger

Seen on the device: after unloading goodix_gt9xx_ts, moving the HOLD switch makes `notifier_sw_hold` call the old `sw_hold_event_notifier_cb`, and the device reboots.

## 2. fiio_device and sysfs attribute registrations are never undone

- `fiio_device_register()` without `fiio_device_unregister()`: aw35615_whole, cw221X_fuel_gauge, fiio-charger-manager, fiio_headset_jack, fusb302, led, msm_drm, sgm41510_charger. Any later `fiio_device_get_data_by_name()` walks over the freed entry. Worse, the pointers it returns get cached: power_board_m21, for example, keeps the fusb302 `charger_protocol_qti module` ops from its probe. Registering again cannot fix that.
- `fiio_device_attribute_register()` without unregister: fusb302 (`cc_state`).

## 3. fiio_attr creates the sysfs files only at its probe

`fiio_attr` (in `fiio_underlay_modules`) creates every attribute on `g_fiio_attrs_list` under `soc:fiio_attr` once, at its own probe, and never updates them. So:

- whether a module's attributes appear depends on load order;
- after a module is unloaded (even one that unregisters), its old sysfs files stay, with `show`/`store` pointing into freed code, and a reloaded module gets no files;
- unbinding `fiio_attr` on the device rebooted it at once (cause unknown; all 18 attribute sets on the list were valid at the time).

## 4. goodix_gt9xx_ts

- **Every boot**: `gtp_request_irq()` gets the IRQ with `request_threaded_irq()`, which leaves it enabled. It then sets `irq_is_disabled` to 1 and calls `gtp_irq_enable()`. The result is an `Unbalanced enable for IRQ 174` WARNING with a backtrace on every boot.
- `gtp_drv_remove()` calls `remove_proc_entry("gt9xx_config", gtp_config_proc)`, passing the entry as its own parent, so `/proc/gt9xx_config` is never removed. Reloading the module then prints a `remove_proc_entry: name 'gt9xx_config'` WARNING.
- See also item 1 (sw_hold notifier).

## 5. fusb302

`fusb30x_remove()` only destroys the workqueue. In addition:

- the two hrtimers (`timer_state_machine`, `timer_mux_machine`) are not cancelled, so a timer still armed at rmmod fires into freed code;
- the fiio_device from item 2 (`charger_protocol_qti module`) and the `cc_state` attribute are never unregistered.

Because power_board_m21 caches its ops, fusb302 cannot be swapped on its own at runtime.

**Every boot (behaviour)**: on 5V USB A-to-C chargers the CC attach is sometimes missed and charging does not start until the cable is replugged. Stock and reconstructed modules behave the same.

## 6. fiio_wakeup

- `event_work` (a delayed work) reschedules itself from `fiio_check_wakeup_work()`, and `fiio_wakeup_module_remove()` never cancels it.
- `data` comes from `kzalloc()` and is never freed. The `fiio_wakelock_power` wakeup source from `wakeup_source_register()` is never unregistered.
- Seen on the device: unloading the stock module and loading the **stock** one again reboots the device within a few seconds to a minute. Cancelling `event_work` before rmmod does not prevent it, so some other leftover remains unidentified.
- `show_active_wakeup()` puts about 7 KB on the stack: two 2048-byte buffers plus `char tmp[100][32]`. The `tmp` index has no bound, so more than 100 wakeup sources overflow it. For names of 32 characters or more, `strncpy()` leaves no terminating NUL.

## 7. fiio_adc_debug_module

Its probe gets each channel with `devm_iio_channel_get()` and then calls `iio_channel_release()` on it by hand. On unbind devm releases the same channel again, a double release that corrupts memory. On the device, unloading it leads to random reboots.

## 8. fiio_externel_key

`fiio_externel_key_init()` does not register the platform driver itself. It starts a kthread (named `my_kthread`) that sleeps 1 s and then registers it. Unloading the module within that second runs freed code, and init returns success before the driver is registered.

## 9. fiio_headset_jack

`headset_jack_get_headset_state_name()` and `headset_jack_get_hs_valid_name()` return a local array on their own stack, which is gone once they return. `fiio_headset_jack_work()` and others print them with `%s`, so when the headset state changes, the `headset is …, valid is …` line in dmesg shows an empty string or garbage. It only affects the log, but it reads a dead stack.

## Runtime swap results

| Module | Result |
|---|---|
| goodix_gt9xx_ts | works once the sw_hold notifier is removed first (item 1); HOLD, suspend and resume work |
| lcd_id, fiio_gpio_debug_module, fiio_uart_debug_module, spi_test_driver | works when the sysfs attribute files are moved as well (item 3) |
| fiio_wakeup | cannot be swapped (item 6) |
| fiio_adc_debug_module | cannot be swapped (item 7) |
| fusb302 and the other power and audio modules | cannot be swapped on their own (items 1, 2, 5) |

## Boot-time swap results (written to vendor_dlkm)

31 reconstructed modules in vendor_dlkm: goodix_gt9xx_ts, hynitron_touch, ts_core, lcd_id, fiio_gpio_key, fiio_externel_key, fiio_sw_hold, fiio_wakeup, fiio_config, led, fiio_snd_soc_dummy_dai, the 4 debug/test modules, and fiio_primary_modules, fiio_underlay_modules, extcon-quec, gw-fpga, fpga_interface, fpga_audio_interface, cs43198, fiio_headset_jack, dac_core_module, anolog_board_m21, cw221X_fuel_gauge, fiio-charger-manager, sgm41510_charger, power_board_m21, fusb302 and aw35615_whole. The device boots, all 310 modules load, and the boot WARNINGs are the same as with the stock modules. Touch, keys, HOLD, charging and the charging LED, USB and charger plugging, and 3.5mm headphone playback and plugging all work (4.4mm balanced output not tested).

gpiolib-quectel, quectel_cci_driver, quectel_cci_test, q_check_kernel_client and aw95016 load from vendor_boot, and the stock camera.ko imports Quectel symbols whose CRCs differ from the reconstructed ones, so they stay stock.

### Full swap, first round (stock camera and Quectel modules kept)

255 rebuilt modules in vendor_boot and 225 in vendor_dlkm; only camera, mmrm_test_module, gpiolib-quectel, quectel_cci_driver, quectel_cci_test and aw95016 stay stock. The device boots, all 310 modules load, with no symbol or version errors and no probe failures; Wi-Fi, Bluetooth and the audio HAL work (the other functions have not been re-tested one by one).

The first full swap hung at the boot screen with nothing in pstore. Bisecting the vendor_boot modules found pinctrl-khaje: the public source reserves GPIOs 0–3 and 14–17 (for TrustZone on the Qualcomm reference design), while the stock module reserves none, and the M21 uses those pins early in boot. The difference is only in data tables (functions, strings, exports and imports are the same), so the comparison tool rated it IDENTICAL. With `patches/kernel_platform/msm-kernel/0016` the tables match stock, .text/.rodata/.data are byte-identical, and the full swap boots.

### Full swap, second round (every rebuilt module except mmrm_test_module)

All 259 vendor_boot and 226 vendor_dlkm modules are rebuilt ones, including camera, the Quectel modules and aw95016; only mmrm_test_module (no public source) stays stock. The stock vendor_boot, vendor_dlkm and vbmeta were first written back to record a stock boot log on the same 5.15.220-m21 kernel, then the rebuilt images were written and compared:

- The device boots, all 310 modules load and the list matches stock; the 5 boot WARNINGs are at the same places as with stock modules; no BUG/Oops, unknown symbols or version mismatches. The other differences are only probe order and timing (deferred probe retries, input device numbers).
- Tested working: touch, volume and playback keys, HOLD, 3.5 mm playback, Bluetooth playback, USB plug/unplug and charging, and switching desktop mode on and off. The 4.4 mm balanced output, DSD playback and the camera are not tested; neither is hynitron touch (the test unit uses goodix, and hynitron reports `not this touchscreen` at probe).

On the first test, wired playback at 96 kHz and above failed (Bluetooth was fine): the audio HAL got EINVAL from hw_params when opening PCM 14 (`MI2S-LPAIF_VA-RX-PRIMARY`), and the player fell back to 48 kHz. Playing silent WAVs with `agmplay` on the device confirmed it: the stock modules open 44.1/48/96/192 kHz, the rebuilt ones fail at 96 kHz and above. The cause is the `msm-stub-rx` rates on that DAI link: the public source has `SNDRV_PCM_RATE_8000_48000`, while the stock stub_dlkm has 8–768 kHz plus DSD formats. The difference is only in the data of the `snd_soc_dai_driver`, so the compare tool reported IDENTICAL (the same kind of difference as pinctrl-khaje above).

Every named `.data`/`.rodata` object of every module was then compared with stock, which found and fixed the fiio_snd_soc_dummy_dai rates and DSD formats, power_board_m21's `is_had_dmode` (without it desktop mode does nothing), ts_core's `suppress_bind_attrs` and the `KEY_F11` in hynitron_touch's gesture key table. After the fixes (audio-kernel `0005`), `agmplay` opens 96/192 kHz, Apple Music streams at 44.1/48/96 kHz reach the DAC at their own rate (real 192 kHz content has not been played yet), and charging stops when desktop mode is turned on and resumes when it is turned off (not run on the stock modules, but `is_had_dmode` now matches stock).
