# 原廠 FiiO 模組的已知 bug

還原 FW 1.1.0 的 36 個 FiiO/Quectel 私有模組（`fiio-modules/`）時，對照原廠 binary 和上機測試找到的問題。還原版刻意保留原廠行為，所以這些 bug 在還原版裡也都存在；這份文件只記錄，不修改。

English: [BUGS_EN.md](BUGS_EN.md)

大部分問題只在**執行中卸載模組（rmmod）**時才會出現，正常開機用不到。少數幾項（標「開機即有」）每次開機都會發生。

## 怎麼找到的

- 靜態：比對原廠 `.ko` 的導入符號（有 register 卻沒有對應的 unregister、cancel、stop），再對照反編譯與還原的原始碼。
- 上機（M21，kernel 5.15.220-m21）：在執行中把原廠模組換成還原版，觀察 dmesg 和重開機情形。幫忙卸載的輔助模組 `fiio_unload_fixup` 只用於除錯，不在本 repo。

## 1. 卸載時沒有取消 notifier

下列模組用 `fiio_register_client()` 向 `fiio_primary_modules` 的 notifier chain 註冊，但沒有導入 `fiio_unregister_client()`。卸載後 chain 裡還留著指向已釋放程式碼的 `notifier_block`，下一次事件就會跳進去：

dac_core_module、fiio-charger-manager、fiio_gpio_key、fiio_headset_jack、fiio_sw_hold、fpga_audio_interface、fpga_interface、goodix_gt9xx_ts、gw-fpga、power_board_m21、sgm41510_charger

上機確認：卸載 goodix_gt9xx_ts 後撥動 HOLD 開關，`notifier_sw_hold` 呼叫到舊的 `sw_hold_event_notifier_cb`，機器重開。

## 2. 卸載時沒有取消 fiio_device 或 sysfs 屬性的註冊

- `fiio_device_register()` 沒有對應的 `fiio_device_unregister()`：aw35615_whole、cw221X_fuel_gauge、fiio-charger-manager、fiio_headset_jack、fusb302、led、msm_drm、sgm41510_charger。其他模組用 `fiio_device_get_data_by_name()` 查這份清單時，會走過已釋放的項目。更麻煩的是，查到的指標會被快取起來（例如 power_board_m21 在 probe 時存下 fusb302 的 `charger_protocol_qti module` ops），所以就算重新註冊也修不好。
- `fiio_device_attribute_register()` 沒有對應的 unregister：fusb302（`cc_state`）。

## 3. fiio_attr 只在 probe 時建立 sysfs 檔案

`fiio_underlay_modules` 裡的 `fiio_attr` 在自己 probe 時，一次把 `g_fiio_attrs_list` 上的屬性全部建立在 `soc:fiio_attr` 底下，之後就不再更新。所以：

- 屬性能不能出現，取決於模組的載入順序。
- 模組卸載後（就算有 unregister），舊的 sysfs 檔案還在，`show`／`store` 指向已釋放的程式碼；重新載入的模組則不會有檔案。
- 上機時 unbind `fiio_attr` 會讓機器立刻重開（原因不明；當下清單上的 18 組屬性都還有效）。

## 4. goodix_gt9xx_ts

- **開機即有**：`gtp_request_irq()` 用 `request_threaded_irq()` 取得 IRQ（此時已啟用），接著把 `irq_is_disabled` 設成 1，再呼叫 `gtp_irq_enable()`。結果每次開機都會出現 `Unbalanced enable for IRQ 174` 的 WARNING 和 backtrace。
- `gtp_drv_remove()` 呼叫 `remove_proc_entry("gt9xx_config", gtp_config_proc)`，把要刪的項目自己當成 parent 傳入，所以 `/proc/gt9xx_config` 永遠刪不掉；重新載入時會出現 `remove_proc_entry: name 'gt9xx_config'` 的 WARNING。
- 另見第 1 項（sw_hold notifier）。

## 5. fusb302

`fusb30x_remove()` 只銷毀 workqueue，而且：

- 沒有取消兩個 hrtimer（`timer_state_machine`、`timer_mux_machine`），卸載時如果計時器還在跑，觸發後會跳進已釋放的程式碼；
- 第 2 項的 fiio_device（`charger_protocol_qti module`）和 `cc_state` 屬性都沒有取消註冊。

因為 power_board_m21 會快取它的 ops，fusb302 無法單獨在執行中替換。

**開機即有（行為觀察）**：用 5V USB A-to-C 線充電時，偶爾偵測不到 CC 而不開始充電，拔插後恢復。原廠與還原版相同。

## 6. fiio_wakeup

- `event_work`（delayed work）會在 `fiio_check_wakeup_work()` 裡自己重新排程，但 `fiio_wakeup_module_remove()` 沒有取消它。
- `data` 用 `kzalloc()` 配置，卸載時沒有釋放；`wakeup_source_register()` 註冊的 `fiio_wakelock_power` 也沒有取消註冊。
- 上機確認：卸載原廠版再載回**原廠版**，之後幾秒到一分鐘內機器就會重開。先取消 `event_work` 再卸載也一樣，所以還有其他殘留沒找到。
- `show_active_wakeup()`：在堆疊上配置約 7 KB（兩個 2048 位元組的緩衝區加上 `char tmp[100][32]`）。`tmp` 的索引沒有上限，wakeup source 超過 100 個就會溢位；名稱長度到 32 個字元時，`strncpy()` 不會補上結尾的 NUL。

## 7. fiio_adc_debug_module

probe 先用 `devm_iio_channel_get()` 取得每個 channel，接著又手動 `iio_channel_release()`。卸載時 devm 會再釋放一次，同一個 channel 被釋放兩次，造成記憶體損壞。上機時卸載它之後，機器會隨機重開。

## 8. fiio_externel_key

`fiio_externel_key_init()` 沒有直接註冊 platform driver，而是開一個 kthread（名稱 `my_kthread`），等 1 秒後才註冊。在這 1 秒內卸載模組，kthread 會執行已釋放的程式碼；而且 init 回傳成功時 driver 其實還沒註冊。

## 9. fiio_headset_jack

`headset_jack_get_headset_state_name()` 和 `headset_jack_get_hs_valid_name()` 回傳自己 stack 上的區域陣列，函式返回後指標就失效。`fiio_headset_jack_work()` 等處用 `%s` 印出它們，所以耳機狀態改變時，dmesg 的 `headset is …, valid is …` 會印出空字串或亂碼。只影響 log，但讀的是已失效的 stack。

## 在執行中替換的實測結果

| 模組 | 結果 |
|---|---|
| goodix_gt9xx_ts | 可替換：需先取消 sw_hold notifier（第 1 項），HOLD、休眠、喚醒都正常 |
| lcd_id、fiio_gpio_debug_module、fiio_uart_debug_module、spi_test_driver | 可替換：需另外搬移 sysfs 屬性檔（第 3 項） |
| fiio_wakeup | 無法替換（第 6 項） |
| fiio_adc_debug_module | 無法替換（第 7 項） |
| fusb302 與其他電源、音訊模組 | 無法單獨替換（第 1、2、5 項） |

## 開機時替換（寫入 vendor_dlkm）的實測結果

vendor_dlkm 換入 31 個重建模組：goodix_gt9xx_ts、hynitron_touch、ts_core、lcd_id、fiio_gpio_key、fiio_externel_key、fiio_sw_hold、fiio_wakeup、fiio_config、led、fiio_snd_soc_dummy_dai、4 個除錯／測試模組，以及 fiio_primary_modules、fiio_underlay_modules、extcon-quec、gw-fpga、fpga_interface、fpga_audio_interface、cs43198、fiio_headset_jack、dac_core_module、anolog_board_m21、cw221X_fuel_gauge、fiio-charger-manager、sgm41510_charger、power_board_m21、fusb302、aw35615_whole。開機正常，310 個模組全部載入，開機 WARNING 與原廠模組相同；觸控、按鍵、HOLD、充電與充電 LED、USB 與充電器插拔、3.5mm 耳機播放與插拔都正常（4.4mm 平衡輸出未測）。

gpiolib-quectel、quectel_cci_driver、quectel_cci_test、q_check_kernel_client、aw95016 由 vendor_boot 載入，而且原廠 camera.ko 導入的 Quectel 符號 CRC 與重建版不同，所以保留原廠版。

### 全部替換：第一輪（保留原廠 camera 與 Quectel 模組）

vendor_boot 換入 255 個、vendor_dlkm 換入 225 個重建模組，只保留原廠的 camera、mmrm_test_module、gpiolib-quectel、quectel_cci_driver、quectel_cci_test、aw95016。開機正常，310 個模組全部載入，沒有符號或版本錯誤，也沒有 probe 失敗；Wi‑Fi、藍牙、audio HAL 正常（其餘功能尚未逐項實測）。

第一次全部替換時卡在開機畫面，pstore 沒有記錄。以二分法逐批替換 vendor_boot 模組，找到原因是 pinctrl-khaje：公開原始碼把 GPIO 0–3、14–17 列為保留（高通參考設計給 TrustZone 用），原廠版不保留任何 GPIO，M21 在開機早期就要用到這些腳位。這個差異只在資料表裡，函式、字串、導出導入都相同，所以比對工具判為 IDENTICAL。`patches/kernel_platform/msm-kernel/0016` 把資料表改回原廠後，.text/.rodata/.data 與原廠逐 byte 相同，全部替換即可正常開機。

### 全部替換：第二輪（除了 mmrm_test_module 的全部重建模組）

vendor_boot 259 個、vendor_dlkm 226 個全部換成重建模組，只保留原廠的 mmrm_test_module（原始碼沒有公開），含 camera、Quectel 模組與 aw95016。先寫回原廠的 vendor_boot、vendor_dlkm、vbmeta，在同一個 5.15.220-m21 kernel 下收集原廠模組的開機 log 當基準，再寫入重建版比對：

- 開機正常，310 個模組全部載入，清單與原廠相同；開機 WARNING 5 個，位置與原廠相同；沒有 BUG/Oops、Unknown symbol 或版本不符。其餘差異只是 probe 順序與時序（deferred probe 重試次數、input 裝置編號）。
- 實測正常：觸控、音量與播放鍵、HOLD、3.5mm 播放、藍牙播放、USB 拔插與充電、桌面模式開關。4.4mm 平衡輸出、DSD 播放、相機未測；hynitron 觸控也沒測到（測試機是 goodix，hynitron probe 時判定 `not this touchscreen`）。

第一次實測時，有線播放 96 kHz 以上會失敗（藍牙正常）：audio HAL 開 PCM 14（`MI2S-LPAIF_VA-RX-PRIMARY`）時 hw_params 回 EINVAL，播放器只能退回 48 kHz。在裝置上用 `agmplay` 播靜音 WAV 確認：原廠模組 44.1/48/96/192 kHz 都能開，重建版 96 kHz 以上都失敗。原因是這條 DAI link 上 `msm-stub-rx` 的取樣率：公開原始碼是 `SNDRV_PCM_RATE_8000_48000`，原廠 stub_dlkm 是 8–768 kHz 並多了 DSD 格式。差異只在資料區的 `snd_soc_dai_driver`，所以比對工具判為 IDENTICAL（和上面的 pinctrl-khaje 同類）。

之後把所有模組有名稱的 `.data`／`.rodata` 物件逐一和原廠比對，另外找到並修正：fiio_snd_soc_dummy_dai 的取樣率與 DSD 格式、power_board_m21 的 `is_had_dmode`（沒設時桌面模式完全不作用）、ts_core 的 `suppress_bind_attrs`、hynitron_touch 手勢按鍵表的 `KEY_F11`。修正後（audio-kernel `0005`）：`agmplay` 的 96/192 kHz 都能開；Apple Music 的 44.1/48/96 kHz 串流都以原取樣率送到 DAC（實際 192 kHz 的音源還沒播過）；開啟桌面模式時停止充電、關閉後恢復充電（原廠模組沒有做同樣的測試，但 `is_had_dmode` 已和原廠相同）。
