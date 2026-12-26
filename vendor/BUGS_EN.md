# Known bugs in the stock FiiO modules

Problems found while reconstructing the 36 FiiO/Quectel private modules of FW 1.1.0 (`fiio-modules/`), by comparing the stock binaries and by testing on the device. The reconstruction first kept the stock behaviour on purpose; these bugs are fixed in commit `236abe0`, items 10 and 11 being found while testing the fixes on the device; item 12 and two boot WARNINGs in Qualcomm modules are fixed in `1c4878d`; item 13 was found and fixed in a later static review; item 14, in a Qualcomm module, was found while testing deep suspend (the stock modules still have them all). Each item says what was fixed, or that it was not. See "Device test after the fixes" for the results.

Chinese version: [BUGS.md](BUGS.md)

Most of these only show up when a module is **unloaded at runtime (rmmod)**, which a normal boot never does. The few marked "every boot" happen on every boot.

## How they were found

- Statically: comparing the imports of the stock `.ko` files (a register without the matching unregister, cancel or stop), then checking the decompiled and reconstructed source.
- On the device (M21, kernel 5.15.220-m21): swapping stock modules for the reconstructed ones at runtime and watching dmesg and reboots. The unload helper used for this, `fiio_unload_fixup`, is a debug tool and is not in this repo.

## 1. Notifiers are never unregistered

These modules register on the `fiio_primary_modules` notifier chains with `fiio_register_client()` but do not import `fiio_unregister_client()`. After rmmod the chain still holds a `notifier_block` pointing into freed code, and the next event jumps into it:

dac_core_module, fiio-charger-manager, fiio_gpio_key, fiio_headset_jack, fiio_sw_hold, fpga_audio_interface, fpga_interface, goodix_gt9xx_ts, gw-fpga, power_board_m21, sgm41510_charger

Seen on the device: after unloading goodix_gt9xx_ts, moving the HOLD switch makes `notifier_sw_hold` call the old `sw_hold_event_notifier_cb`, and the device reboots.

**Fixed (`236abe0`)**: each of these 11 modules unregisters all of its notifiers with `fiio_unregister_client()` on remove.

## 2. fiio_device and sysfs attribute registrations are never undone

- `fiio_device_register()` without `fiio_device_unregister()`: aw35615_whole, cw221X_fuel_gauge, fiio-charger-manager, fiio_headset_jack, fusb302, led, msm_drm, sgm41510_charger. Any later `fiio_device_get_data_by_name()` walks over the freed entry. Worse, the pointers it returns get cached: power_board_m21, for example, keeps the fusb302 `charger_protocol_qti module` ops from its probe. Registering again cannot fix that.
- `fiio_device_attribute_register()` without unregister: fusb302 (`cc_state`).

**Fixed (`236abe0`)**: these 8 modules unregister their fiio_device on remove (msm_drm in `dsi_panel_put()`, through display-drivers patch `0003`; `symvers/fiio-private.symvers` gains the stock CRC of `fiio_device_unregister`), and fusb302 also unregisters `cc_state`. `fiio_device_unregister()` and `fiio_device_get_by_name()` now hold the list mutex. Cached pointers (such as the fusb302 ops power_board_m21 keeps) are not handled, so those modules still cannot be swapped on their own.

## 3. fiio_attr creates the sysfs files only at its probe

`fiio_attr` (in `fiio_underlay_modules`) creates every attribute on `g_fiio_attrs_list` under `soc:fiio_attr` once, at its own probe, and never updates them. So:

- whether a module's attributes appear depends on load order;
- after a module is unloaded (even one that unregisters), its old sysfs files stay, with `show`/`store` pointing into freed code, and a reloaded module gets no files;
- unbinding `fiio_attr` on the device rebooted it at once (cause unknown; all 18 attribute sets on the list were valid at the time).

**Fixed (`236abe0`)**: `fiio_primary_modules` now manages the files. At probe `fiio_attr` calls the new export `fiio_device_attribute_attach()`, which creates every registered set; sets registered later are created at once, and `fiio_device_attribute_unregister()` removes the files too. At remove `fiio_attr` calls `fiio_device_attribute_detach()`, which removes them all. Every list operation holds the mutex. The cause of the reboot on unbind was not found, but with the fix unbind and bind work on the device without a reboot.

**Limitation**: re-created files get the default mode the driver defines. `/vendor/etc/init/hw/init.fiio.common.rc` sets them to `0666` only at boot, so after unbinding and binding `fiio_attr` or reloading a module the system services cannot write them (`EACCES` in logcat). With `ts_screen_off` unwritable, for example, touch stays suspended and does not respond after the screen turns on. A reboot, or running the init.rc `chmod`s again, restores them.

## 4. goodix_gt9xx_ts

- **Every boot**: `gtp_request_irq()` gets the IRQ with `request_threaded_irq()`, which leaves it enabled. It then sets `irq_is_disabled` to 1 and calls `gtp_irq_enable()`. The result is an `Unbalanced enable for IRQ <n>` WARNING (the IRQ number changes between boots, e.g. 175, 184, 188) with a backtrace on every boot.
- `gtp_drv_remove()` calls `remove_proc_entry("gt9xx_config", gtp_config_proc)`, passing the entry as its own parent, so `/proc/gt9xx_config` is never removed. Reloading the module then prints a `remove_proc_entry: name 'gt9xx_config'` WARNING.
- See also item 1 (sw_hold notifier).
- Removed while the screen is off (`power-off-sleep` has already disabled the regulators), `gtp_drv_remove()` calls `gtp_power_off()` again, giving an `unbalanced disables for eldo1_3v0` WARNING.

**Fixed (`236abe0`)**: after `request_threaded_irq()` `irq_is_disabled` is set to 0 and `gtp_irq_enable()` is no longer called; `/proc/gt9xx_config` is removed with `proc_remove()`; remove unregisters the sw_hold notifier. Remove no longer powers off again when `POWER_OFF_MODE` is already set.

## 5. fusb302

`fusb30x_remove()` only destroys the workqueue. In addition:

- the two hrtimers (`timer_state_machine`, `timer_mux_machine`) are not cancelled, so a timer still armed at rmmod fires into freed code;
- the fiio_device from item 2 (`charger_protocol_qti module`) and the `cc_state` attribute are never unregistered.

Because power_board_m21 caches its ops, fusb302 cannot be swapped on its own at runtime.

**Every boot (behaviour)**: on 5V USB A-to-C chargers the CC attach is sometimes missed and charging does not start until the cable is replugged. Stock and reconstructed modules behave the same.

**Fixed (`236abe0`)**: remove unregisters the fiio_device and `cc_state`, stops both hrtimers with `hrtimer_cancel()`, and only then destroys the workqueue. The missed CC attach has no known cause and is **not fixed**.

## 6. fiio_wakeup

- `event_work` (a delayed work) reschedules itself from `fiio_check_wakeup_work()`, and `fiio_wakeup_module_remove()` never cancels it.
- `data` comes from `kzalloc()` and is never freed. The `fiio_wakelock_power` wakeup source from `wakeup_source_register()` is never unregistered.
- Seen on the device: unloading the stock module and loading the **stock** one again reboots the device within a few seconds to a minute. Cancelling `event_work` before rmmod does not prevent it, so some other leftover remains unidentified.
- `show_active_wakeup()` puts about 7 KB on the stack: two 2048-byte buffers plus `char tmp[100][32]`. The `tmp` index has no bound, so more than 100 wakeup sources overflow it. For names of 32 characters or more, `strncpy()` leaves no terminating NUL.

**Fixed (`236abe0`)**: remove clears `send_event_flag`, calls `cancel_delayed_work_sync()`, releases the wakelock if held, calls `wakeup_source_unregister()` and frees `data`. `show_active_wakeup()` uses one buffer from `kzalloc()` and prints each name with `%.*s` instead of copying it into a fixed array (names are no longer cut at 31 characters). The other leftover behind the stock module's reboot after reloading was not found, but with the fix the device did not reboot within 60-75 s of an unload and reload.

## 7. fiio_adc_debug_module

Its probe gets each channel with `devm_iio_channel_get()` and then calls `iio_channel_release()` on it by hand. On unbind devm releases the same channel again, a double release that corrupts memory. On the device, unloading it leads to random reboots.

**Fixed (`236abe0`)**: probe and `set_adc_channel` use `iio_channel_get()` and release the channels themselves: a channel set again is released first, `release_adc_channel` sets it to NULL after releasing, and remove releases any channel still held and frees the list. Reading checks that the channel exists, and a failed `kzalloc()` no longer dereferences NULL.

## 8. fiio_externel_key

`fiio_externel_key_init()` does not register the platform driver itself. It starts a kthread (named `my_kthread`) that sleeps 1 s and then registers it. Unloading the module within that second runs freed code, and init returns success before the driver is registered.

**Fixed (`236abe0`)**: a delayed work registers the driver after the same 1 s; exit calls `cancel_delayed_work_sync()` first and unregisters only if the driver was registered. The 1 s delay is kept so probe timing does not change, so init still returns before the driver is registered. The driver's remove has its own problem, see item 10.

## 9. fiio_headset_jack

`headset_jack_get_headset_state_name()` and `headset_jack_get_hs_valid_name()` return a local array on their own stack, which is gone once they return. `fiio_headset_jack_work()` and others print them with `%s`, so when the headset state changes, the `headset is …, valid is …` line in dmesg shows an empty string or garbage. It only affects the log, but it reads a dead stack.

**Fixed (`236abe0`)**: both now return constant strings (a table for the 16 `headset_state` combinations), with the text the stock module meant to print.

## 10. fiio_externel_key: remove frees nothing

Found while testing the item 8 fix on the device: `fiio_externel_key_remove()` only unregisters the attributes. It does not free the two IRQs (`externel_key_hold`, `externel_key_hall`) or the three GPIOs, and cancels no delayed work. `det_work` reschedules itself, so within seconds of an unload it runs freed code and the device reboots; a reload also fails to request the GPIOs, which are still taken. Probe also requests the IRQs before `INIT_DELAYED_WORK()`, so a handler could queue an uninitialised work.

**Fixed (`236abe0`)**: the works are initialised before the IRQs are requested; only the GPIOs and IRQs actually obtained are recorded; remove frees the IRQs (with `disable_irq_wake()`), calls `cancel_delayed_work_sync()` on all 5 works, and frees the GPIOs and `data`.

## 11. ts_core caches the touchscreen driver

Found while testing the fixes on the device: at load ts_core stores the touchscreen driver's `struct ts_device` (goodix or hynitron) in its own `device_used` and never updates it. When the touchscreen module is unloaded, `ts_core_set_vaild_tp(…, false)` clears only the copy in `fiio_primary_modules`, and ts_core's `device_used` still points into the unloaded module. msm_drm calls `is_gesture_wakeup()` on every screen on and off, which calls the freed `get_gesture_enable()`, and the device reboots (seen when turning the screen on after unloading goodix, and when turning it off after reloading goodix).

**Fixed (`236abe0`)**: ts_core no longer caches the driver; it looks up the current one on every call and checks that `get_gesture_enable` is set. Item 13 covers the locking during the call.

## 12. cw221X declares read-only attributes writable

**Every boot**: `cw_batt_id`, `cw_batt_capacity` and `cw_batt_soh` in `cw221X_fuel_gauge` are declared `__ATTR(…, 0644, …_show, NULL)`: write permission but no `store`. When `fiio_attr` creates the files, `device_create_file()` prints a WARNING for each (3 per boot, and again whenever `fiio_attr` is bound).

**Fixed (`1c4878d`)**: the three attributes are `0444`. The values read are unchanged.

## 13. Problems on unbind, failed probe and concurrency

Found by static review; these only matter on unbind, when probe fails halfway, or when two paths run at the same time. Normal boot and operation were tested with the fixes; unbinding was not tested on the device.

**Fixed**. What stock does and what the fixed modules do:

- **gw-fpga**
  - Stock: probe never sets the SPI drvdata, so remove dereferences NULL on unbind; remove unregisters a regulator notifier that was never registered and does not stop the self-rearming delayed work, the update work or the workqueue; the three power GPIOs (`gpio,fpga_pwr_en` and the others) are never freed, and GPIOs whose request failed are still driven, read and freed; a failed probe leaks its memory.
  - Fixed: the drvdata is set once the manager is registered; remove stops the notifier, sysfs and the manager, cancels both works, destroys the queue and frees. Only GPIOs actually obtained are used and freed. A CS named in the DT that cannot be set up fails the probe, and a GPIO lookup returning `-EPROBE_DEFER` defers it.
- **fiio_sw_hold**
  - Stock: remove leaves the IRQ, both delayed works, the GPIO and the allocated state, so after unloading the IRQ can jump into freed code; a failed probe calls `input_unregister_device()` once too often on the devm-managed input device and leaves the global pointer set; the exported `report_sw_hold_key_check()` dereferences NULL when the driver is not there.
  - Fixed: remove stops the notifier, sysfs and the IRQ, cancels both works, frees the GPIO and the state and clears the global pointer. The exported function shares a mutex with remove and checks that the driver is there.
- **hynitron_touch**
  - Stock: the IRQ thread calls `flush_workqueue()`, but remove destroys the queue before `free_irq()`, and frees the IRQ even if requesting it failed; the firmware update and the report work share one queue, and the update waits for the IRQ thread in `disable_irq()` while the IRQ thread flushes that queue, so each can wait for the other.
  - Fixed: remove first drops the entry points (ts_core, the HOLD notifier, sysfs, the debug tool), waits for the firmware update, resume and ESD works that re-enable the IRQ, frees the IRQ (only if it was obtained), then cancels the report work and destroys the queue. The firmware update runs on `system_long_wq`.
- **goodix_gt9xx_ts**
  - Stock: a probe that fails after the IRQ or poll timer started frees `ts` while it is in use; the driver withdraws from ts_core only at module exit, after `ts` was freed.
  - Fixed: a failing probe stops the IRQ or timer before freeing; remove withdraws first.
- **ts_core and the choice of touch driver** (registered in `fiio_primary_modules`)
  - Stock: calls into the touch driver take no lock, so the driver can be removed during a call; two drivers probing at once can both be selected; a failed probe keeps its selection, and every later probe is refused; remove does not cancel a pending retry.
  - Fixed: a read-write lock is held from looking up the driver until the call returns (`ts_core_hold_vaild_tp`, `ts_core_release_vaild_tp`) and taken for writing when the driver changes, so remove waits for a call in progress. `try_to_ping()` checks and selects under the write lock; ts_core calls the driver only after its probe succeeded and called `ts_core_set_vaild_tp_ready()`; a failed probe withdraws the selection, and only the selected driver can withdraw itself. ts_core's remove cancels the retry.
- **msm_drm**
  - Stock: compares the panel name, which lives in the touch module, without the lock, and keeps using ts_core's "ts module" data even after ts_core is unloaded.
  - Fixed (display-drivers patch `0003`): it calls `ts_core_vaild_tp_is()` and `ts_core_gesture_wakeup()` of `fiio_primary_modules`, which do the work under the lock. With a `fiio_primary_modules` that lacks them (stock or an older rebuild) this msm_drm does not load, and the packing check refuses the combination.
- **fiio_load**
  - Stock: walks the registry and runs the load_work hooks without a lock, and `fiio_device_unregister()` does not wait for a running hook.
  - Fixed: it calls `fiio_device_load_all()`, which runs the hooks from a snapshot of the list, checks that each driver is still registered, and holds a read-write lock while a hook runs; `fiio_device_unregister()` returns only after it has finished.

The function sizes of these modules therefore differ from stock (for those changed in 1.1.1 see `results/fw-1.1.1.txt`).

## 14. qseecom_dlkm cancels uninitialised work on suspend

This is in Qualcomm's public source, and the rebuilt module compares as IDENTICAL to stock. `qseecom_init_bus()` initialises `bw_scale_down_timer` and `bw_inactive_req_ws` only when the device tree has `qcom,support-bus-scaling`, which the M21 does not; `qseecom_suspend()` cancels both every time, so every suspend triggers a WARNING in `__flush_work()` (98 times in about 31 minutes on 2026-12-26). Suspending still works, but each one prints a backtrace and pushes older messages out of the kernel log.

Static review also found that if `clk_access_cnt` is not 0 at suspend, `qseecom_resume()` calls `mod_timer()` on the uninitialised timer and hits `BUG_ON(!timer->function)`. This has not happened in testing.

**Fixed (`patches/vendor/qcom/opensource/securemsm-kernel/0002`)**: like every other user, check `support_bus_scaling` first and leave the timer and the work alone without it. The clocks are still turned off on suspend and back on on resume. Device test on 2026-12-26: 25 suspends in about 10 minutes with the screen off, 0 WARNINGs, and it woke up normally.

## Device test after the fixes

The fixed modules (`236abe0`) written to an M21:

- Boot: all 310 modules load, with no BUG/Oops, unknown symbols or version errors. Boot WARNINGs go from 5 to 4: the goodix `Unbalanced enable for IRQ` is gone, and the other 4 (three cw221X attributes, `cw_batt_id`, `cw_batt_capacity` and `cw_batt_soh`, with write permission but no `store`, and a device link) are as with stock. Attributes registered after `fiio_attr` probes get their files at once.
- Unload and reload at runtime (without `fiio_unload_fixup`):

| Module / action | Stock | Fixed |
|---|---|---|
| fiio_adc_debug_module | random reboots after unloading | two unload/load cycles work; its attribute files go and come back |
| fiio_wakeup | reboots within a minute of reloading | no reboot within 60-75 s of an unload and load; the wakeup source list is fine |
| fiio_externel_key | reboots within seconds of unloading (item 10) | unload, load, and unload within 1 s of loading all work; no reboot within 60 s |
| unbind/bind `fiio_attr` | reboots at once | works: unbind removes every attribute file, bind brings all 79 back |
| goodix_gt9xx_ts | HOLD after unloading reboots (item 1), screen on reboots (item 11) | HOLD and screen off/on while unloaded work; after reloading, touch, HOLD, suspend and resume work |

Playback through 4.4 mm balanced headphones (FLAC, 24-bit/96 kHz, in FiiO Music) works, with the DAC at 96 kHz; on plugging in, the log shows `headset is bal 4.4mm, , valid is balance`, the strings fixed by item 9. A 24-bit/192 kHz FLAC played in Google Files goes out of AudioFlinger at 192 kHz (float) and reaches the DAC at 192 kHz.

Binding `fiio_attr` again repeats the WARNINGs for the three cw221X attributes (a stock attribute definition problem, harmless; fixed by item 12). Modules whose pointers other modules cache, such as fusb302 (item 2), were not tested.

## All boot WARNINGs removed (2026-12-04)

main's regular kernel 5.15.223 (`5.15.223-m21-android13-8-g59414d894462`) with the stock modules boots with 6 WARNINGs:

| WARNING | Module | Fix |
|---|---|---|
| `Unbalanced enable for IRQ` | goodix_gt9xx_ts | item 4 (`236abe0`) |
| `device_create_file` ×3 | fiio_underlay_modules (cw221X attributes) | item 12 (`1c4878d`) |
| `device_links_driver_bound` | msm_kgsl | `patches/vendor/qcom/opensource/graphics-kernel/0003` |
| `must wait for perf domains to be created` | sched_walt | `patches/kernel_platform/msm-kernel/0018` |

The last two are in Qualcomm modules:

- **msm_kgsl**: `iommu_probe_user_context()` links the GPU to the `gfx3d_user` context bank device with a managed device link, from within the GPU probe. No driver ever binds that device, so the link stays dormant and `device_links_driver_bound()` hits a `WARN_ON` when the GPU driver binds. The link only orders system suspend, which a stateless link does too; it is now stateless and removed in `kgsl_iommu_close()` and on the probe error path.
- **sched_walt**: `rebuild_sd_workfn()` requeues itself until every CPU has an energy-model perf domain. On the M21 the cpufreq driver that creates them often probes later, so some boots print a WARNING. Waiting is the designed behaviour, so the `WARN_ONCE` is gone. With the stock module this WARNING does not appear on every boot.

Rebuilt the regular modules with `scripts/build-vendor-modules.sh`, packed them with `scripts/mkimg.sh` and wrote vendor_dlkm, vendor_boot and vbmeta to the M21; system_dlkm stays stock, and boot is main's regular build patched by APatch. Results:

- 0 boot WARNINGs; no BUG/Oops, unknown symbols or version mismatches; 310 modules load.
- kgsl's device link to `gfx3d_user` shows `not tracked` (stateless); the three cw221X attributes are `-r--r--r--` and read normally.
- Wi-Fi, Bluetooth, charging, audio, the play/pause key, touch, DSD playback in FiiO Music and waking after screen-off all work; root works.

The slim kernel (main's `VARIANT=slim`, same release string) was tested too: the same fixes rebuilt with `SLIM=1`, packed with `SLIM=1 scripts/mkimg.sh`, and vendor_boot, vendor_dlkm, system_dlkm, vbmeta and boot all written. Same result: 0 boot WARNINGs (the unfixed slim set of 2026-12-03 had 4), 310 modules load, and the functions above and root all work.

## Runtime swap results

This section and the next (boot-time swap) are results from before the fixes (the reconstruction that behaves like stock); the results after the fixes are in the previous section.

| Module | Result |
|---|---|
| goodix_gt9xx_ts | works once the sw_hold notifier is removed first (item 1); HOLD, suspend and resume work |
| lcd_id, fiio_gpio_debug_module, fiio_uart_debug_module, spi_test_driver | works when the sysfs attribute files are moved as well (item 3) |
| fiio_wakeup | cannot be swapped (item 6) |
| fiio_adc_debug_module | cannot be swapped (item 7) |
| fusb302 and the other power and audio modules | cannot be swapped on their own (items 1, 2, 5) |

## Boot-time swap results (written to vendor_dlkm)

31 reconstructed modules in vendor_dlkm: goodix_gt9xx_ts, hynitron_touch, ts_core, lcd_id, fiio_gpio_key, fiio_externel_key, fiio_sw_hold, fiio_wakeup, fiio_config, led, fiio_snd_soc_dummy_dai, the 4 debug/test modules, and fiio_primary_modules, fiio_underlay_modules, extcon-quec, gw-fpga, fpga_interface, fpga_audio_interface, cs43198, fiio_headset_jack, dac_core_module, anolog_board_m21, cw221X_fuel_gauge, fiio-charger-manager, sgm41510_charger, power_board_m21, fusb302 and aw35615_whole. The device boots, all 310 modules load, and the boot WARNINGs are the same as with the stock modules. Touch, keys, HOLD, charging and the charging LED, USB and charger plugging, and 3.5mm headphone playback and plugging all work (4.4mm balanced output was not tested at this stage; it was tested after the fixes, see "Device test after the fixes").

gpiolib-quectel, quectel_cci_driver, quectel_cci_test, q_check_kernel_client and aw95016 load from vendor_boot, and the stock camera.ko imports Quectel symbols whose CRCs differ from the reconstructed ones, so they stay stock at this stage (the second round below swaps them together with camera.ko).

### Full swap, first round (stock camera and Quectel modules kept)

255 rebuilt modules in vendor_boot and 225 in vendor_dlkm; only camera, mmrm_test_module, gpiolib-quectel, quectel_cci_driver, quectel_cci_test and aw95016 stay stock. The device boots, all 310 modules load, with no symbol or version errors and no probe failures; Wi-Fi, Bluetooth and the audio HAL work (the other functions have not been re-tested one by one).

The first full swap hung at the boot screen with nothing in pstore. Bisecting the vendor_boot modules found pinctrl-khaje: the public source reserves GPIOs 0–3 and 14–17 (for TrustZone on the Qualcomm reference design), while the stock module reserves none, and the M21 uses those pins early in boot. The difference is only in data tables (functions, strings, exports and imports are the same), so the comparison tool rated it IDENTICAL. With `patches/kernel_platform/msm-kernel/0016` the tables match stock, .text/.rodata/.data are byte-identical, and the full swap boots.

### Full swap, second round (every rebuilt module except mmrm_test_module)

All 259 vendor_boot and 226 vendor_dlkm modules are rebuilt ones, including camera, the Quectel modules and aw95016; only mmrm_test_module (no public source) stays stock. The stock vendor_boot, vendor_dlkm and vbmeta were first written back to record a stock boot log on the same 5.15.220-m21 kernel, then the rebuilt images were written and compared:

- The device boots, all 310 modules load and the list matches stock; the 5 boot WARNINGs are at the same places as with stock modules; no BUG/Oops, unknown symbols or version mismatches. The other differences are only probe order and timing (deferred probe retries, input device numbers).
- Tested working: touch, volume and playback keys, HOLD, 3.5 mm playback, Bluetooth playback, USB plug/unplug and charging, and switching desktop mode on and off. The 4.4 mm balanced output was not tested in this round; it was tested after the fixes (see "Device test after the fixes"). Not tested: DSD playback (tested on 2026-12-04, see "All boot WARNINGs removed"); hynitron touch (the test unit uses goodix, and hynitron reports `not this touchscreen` at probe). The M21 has no camera, so camera.ko was only checked to load.

On the first test, wired playback at 96 kHz and above failed (Bluetooth was fine): the audio HAL got EINVAL from hw_params when opening PCM 14 (`MI2S-LPAIF_VA-RX-PRIMARY`), and the player fell back to 48 kHz. Playing silent WAVs with `agmplay` on the device confirmed it: the stock modules open 44.1/48/96/192 kHz, the rebuilt ones fail at 96 kHz and above. The cause is the `msm-stub-rx` rates on that DAI link: the public source has `SNDRV_PCM_RATE_8000_48000`, while the stock stub_dlkm has 8–768 kHz plus DSD formats. The difference is only in the data of the `snd_soc_dai_driver`, so the compare tool reported IDENTICAL (the same kind of difference as pinctrl-khaje above).

Every named `.data`/`.rodata` object of every module was then compared with stock, which found and fixed the fiio_snd_soc_dummy_dai rates and DSD formats, power_board_m21's `is_had_dmode` (without it desktop mode does nothing), ts_core's `suppress_bind_attrs` and the `KEY_F11` in hynitron_touch's gesture key table. After the fixes (audio-kernel `0005`), `agmplay` opens 96/192 kHz, Apple Music streams at 44.1/48/96 kHz reach the DAC at their own rate (real 192 kHz content was only played after the fixes, see "Device test after the fixes"), and charging stops when desktop mode is turned on and resumes when it is turned off (not run on the stock modules, but `is_had_dmode` now matches stock).
