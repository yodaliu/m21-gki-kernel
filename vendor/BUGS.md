# 原廠 FiiO 模組的已知 bug

還原 FW 1.1.0 的 36 個 FiiO/Quectel 私有模組（`fiio-modules/`）時，對照原廠 binary 和上機測試找到的問題。還原版原本刻意保留原廠行為，這些 bug 已在 commit `236abe0` 一次修正，其中第 10、11 項是修正後上機測試時才找到的；第 12 項和 Qualcomm 模組的兩個開機 WARNING 在 `1c4878d` 修正，第 13 項是之後的靜態審查找到並修正的；第 14 項是 Qualcomm 模組的問題，測試深層休眠時找到（原廠模組仍有這些 bug）；每一項標出修正內容，沒修的也註明。修正後的上機結果見「修正後的上機實測」。

English: [BUGS_EN.md](BUGS_EN.md)

大部分問題只在**執行中卸載模組（rmmod）**時才會出現，正常開機用不到。少數幾項（標「開機即有」）每次開機都會發生。

## 怎麼找到的

- 靜態：比對原廠 `.ko` 的導入符號（有 register 卻沒有對應的 unregister、cancel、stop），再對照反編譯與還原的原始碼。
- 上機（M21，kernel 5.15.220-m21）：在執行中把原廠模組換成還原版，觀察 dmesg 和重開機情形。幫忙卸載的輔助模組 `fiio_unload_fixup` 只用於除錯，不在本 repo。

## 1. 卸載時沒有取消 notifier

下列模組用 `fiio_register_client()` 向 `fiio_primary_modules` 的 notifier chain 註冊，但沒有導入 `fiio_unregister_client()`。卸載後 chain 裡還留著指向已釋放程式碼的 `notifier_block`，下一次事件就會跳進去：

dac_core_module、fiio-charger-manager、fiio_gpio_key、fiio_headset_jack、fiio_sw_hold、fpga_audio_interface、fpga_interface、goodix_gt9xx_ts、gw-fpga、power_board_m21、sgm41510_charger

上機確認：卸載 goodix_gt9xx_ts 後撥動 HOLD 開關，`notifier_sw_hold` 呼叫到舊的 `sw_hold_event_notifier_cb`，機器重開。

**已修正（`236abe0`）**：這 11 個模組在 remove 時用 `fiio_unregister_client()` 取消自己註冊的全部 notifier。

## 2. 卸載時沒有取消 fiio_device 或 sysfs 屬性的註冊

- `fiio_device_register()` 沒有對應的 `fiio_device_unregister()`：aw35615_whole、cw221X_fuel_gauge、fiio-charger-manager、fiio_headset_jack、fusb302、led、msm_drm、sgm41510_charger。其他模組用 `fiio_device_get_data_by_name()` 查這份清單時，會走過已釋放的項目。更麻煩的是，查到的指標會被快取起來（例如 power_board_m21 在 probe 時存下 fusb302 的 `charger_protocol_qti module` ops），所以就算重新註冊也修不好。
- `fiio_device_attribute_register()` 沒有對應的 unregister：fusb302（`cc_state`）。

**已修正（`236abe0`）**：這 8 個模組在 remove 時取消 fiio_device 註冊（msm_drm 在 `dsi_panel_put()`，改在 display-drivers 的 `0003` patch，`symvers/fiio-private.symvers` 加上原廠 `fiio_device_unregister` 的 CRC）；fusb302 也取消 `cc_state`。`fiio_device_unregister()`、`fiio_device_get_by_name()` 改為持有清單的 mutex。快取的指標（例如 power_board_m21 存下的 fusb302 ops）沒有處理，所以這類模組仍不能單獨替換。

## 3. fiio_attr 只在 probe 時建立 sysfs 檔案

`fiio_underlay_modules` 裡的 `fiio_attr` 在自己 probe 時，一次把 `g_fiio_attrs_list` 上的屬性全部建立在 `soc:fiio_attr` 底下，之後就不再更新。所以：

- 屬性能不能出現，取決於模組的載入順序。
- 模組卸載後（就算有 unregister），舊的 sysfs 檔案還在，`show`／`store` 指向已釋放的程式碼；重新載入的模組則不會有檔案。
- 上機時 unbind `fiio_attr` 會讓機器立刻重開（原因不明；當下清單上的 18 組屬性都還有效）。

**已修正（`236abe0`）**：檔案改由 `fiio_primary_modules` 管理。`fiio_attr` probe 時呼叫新導出的 `fiio_device_attribute_attach()` 建立已註冊的全部屬性，之後註冊的屬性立刻建立，`fiio_device_attribute_unregister()` 會一併刪除檔案；`fiio_attr` remove 時呼叫 `fiio_device_attribute_detach()` 刪除全部檔案。清單操作都持有 mutex。unbind 時重開的原因沒有查到，但修正後上機 unbind／bind 都正常，沒有重開。

**限制**：重新建立的檔案權限是驅動定義的預設值。`/vendor/etc/init/hw/init.fiio.common.rc` 只在開機時把這些檔案改成 `0666`，所以 unbind／bind `fiio_attr` 或重新載入模組後，系統服務會寫不進去（logcat 出現 `EACCES`）。例如 `ts_screen_off` 寫不進去時，觸控會停在休眠，亮屏後沒有反應。重開機，或照 init.rc 重新 `chmod` 就會恢復。

## 4. goodix_gt9xx_ts

- **開機即有**：`gtp_request_irq()` 用 `request_threaded_irq()` 取得 IRQ（此時已啟用），接著把 `irq_is_disabled` 設成 1，再呼叫 `gtp_irq_enable()`。結果每次開機都會出現 `Unbalanced enable for IRQ <n>` 的 WARNING（IRQ 編號每次開機不同，例如 175、184、188）和 backtrace。
- `gtp_drv_remove()` 呼叫 `remove_proc_entry("gt9xx_config", gtp_config_proc)`，把要刪的項目自己當成 parent 傳入，所以 `/proc/gt9xx_config` 永遠刪不掉；重新載入時會出現 `remove_proc_entry: name 'gt9xx_config'` 的 WARNING。
- 另見第 1 項（sw_hold notifier）。
- 螢幕關閉時（`power-off-sleep` 已關掉 regulator）卸載，`gtp_drv_remove()` 又呼叫一次 `gtp_power_off()`，出現 `unbalanced disables for eldo1_3v0` 的 WARNING。

**已修正（`236abe0`）**：`request_threaded_irq()` 之後把 `irq_is_disabled` 設成 0，不再呼叫 `gtp_irq_enable()`；改用 `proc_remove()` 刪除 `/proc/gt9xx_config`；remove 時取消 sw_hold notifier。已處於 `POWER_OFF_MODE` 時，remove 不再重複關電。

## 5. fusb302

`fusb30x_remove()` 只銷毀 workqueue，而且：

- 沒有取消兩個 hrtimer（`timer_state_machine`、`timer_mux_machine`），卸載時如果計時器還在跑，觸發後會跳進已釋放的程式碼；
- 第 2 項的 fiio_device（`charger_protocol_qti module`）和 `cc_state` 屬性都沒有取消註冊。

因為 power_board_m21 會快取它的 ops，fusb302 無法單獨在執行中替換。

**開機即有（行為觀察）**：用 5V USB A-to-C 線充電時，偶爾偵測不到 CC 而不開始充電，拔插後恢復。原廠與還原版相同。

**已修正（`236abe0`）**：remove 時取消 fiio_device 與 `cc_state` 的註冊，再用 `hrtimer_cancel()` 停掉兩個 hrtimer，最後才銷毀 workqueue。CC 偵測不到的問題原因不明，**沒有修正**。

## 6. fiio_wakeup

- `event_work`（delayed work）會在 `fiio_check_wakeup_work()` 裡自己重新排程，但 `fiio_wakeup_module_remove()` 沒有取消它。
- `data` 用 `kzalloc()` 配置，卸載時沒有釋放；`wakeup_source_register()` 註冊的 `fiio_wakelock_power` 也沒有取消註冊。
- 上機確認：卸載原廠版再載回**原廠版**，之後幾秒到一分鐘內機器就會重開。先取消 `event_work` 再卸載也一樣，所以還有其他殘留沒找到。
- `show_active_wakeup()`：在堆疊上配置約 7 KB（兩個 2048 位元組的緩衝區加上 `char tmp[100][32]`）。`tmp` 的索引沒有上限，wakeup source 超過 100 個就會溢位；名稱長度到 32 個字元時，`strncpy()` 不會補上結尾的 NUL。

**已修正（`236abe0`）**：remove 時清掉 `send_event_flag` 後 `cancel_delayed_work_sync()`、釋放仍持有的 wakelock、`wakeup_source_unregister()`，再釋放 `data`。`show_active_wakeup()` 改用 `kzalloc()` 的單一緩衝區，直接用 `%.*s` 印出每個名稱，不再複製到固定大小的陣列（名稱也不再被截到 31 字元）。原廠版重新載入後重開的其他殘留沒有查到，但修正後上機卸載再載入，等 60–75 秒都沒有重開。

## 7. fiio_adc_debug_module

probe 先用 `devm_iio_channel_get()` 取得每個 channel，接著又手動 `iio_channel_release()`。卸載時 devm 會再釋放一次，同一個 channel 被釋放兩次，造成記憶體損壞。上機時卸載它之後，機器會隨機重開。

**已修正（`236abe0`）**：probe 與 `set_adc_channel` 改用 `iio_channel_get()`，自己管理釋放：重設前先釋放舊的、`release_adc_channel` 釋放後清成 NULL、remove 時釋放仍持有的 channel 並釋放清單；讀取前檢查 channel 是否存在，`kzalloc()` 失敗也不再解參考 NULL。

## 8. fiio_externel_key

`fiio_externel_key_init()` 沒有直接註冊 platform driver，而是開一個 kthread（名稱 `my_kthread`），等 1 秒後才註冊。在這 1 秒內卸載模組，kthread 會執行已釋放的程式碼；而且 init 回傳成功時 driver 其實還沒註冊。

**已修正（`236abe0`）**：改用 delayed work，同樣延遲 1 秒註冊；exit 時先 `cancel_delayed_work_sync()`，只有已註冊時才取消註冊。保留 1 秒延遲是為了不改變 probe 時序，所以 init 回傳時 driver 仍還沒註冊。driver 的 remove 另有問題，見第 10 項。

## 9. fiio_headset_jack

`headset_jack_get_headset_state_name()` 和 `headset_jack_get_hs_valid_name()` 回傳自己 stack 上的區域陣列，函式返回後指標就失效。`fiio_headset_jack_work()` 等處用 `%s` 印出它們，所以耳機狀態改變時，dmesg 的 `headset is …, valid is …` 會印出空字串或亂碼。只影響 log，但讀的是已失效的 stack。

**已修正（`236abe0`）**：兩個函式改為回傳常數字串（`headset_state` 的 16 種組合用查表），輸出文字和原廠想印的相同。

## 10. fiio_externel_key 的 remove 沒有釋放資源

修正第 8 項後上機測試時發現：`fiio_externel_key_remove()` 只取消屬性註冊，沒有釋放兩個 IRQ（`externel_key_hold`、`externel_key_hall`）與三個 GPIO，也沒有取消 delayed work。`det_work` 會自己重新排程，所以卸載後幾秒內就跑進已釋放的程式碼，機器重開；重新載入時 GPIO 也因為還被佔用而 request 失敗。另外 probe 在 `INIT_DELAYED_WORK()` 之前就先 request IRQ，handler 可能排程尚未初始化的 work。

**已修正（`236abe0`）**：先初始化 work 再 request IRQ；記錄實際取得的 GPIO 與 IRQ（失敗時不留下編號）；remove 時釋放 IRQ（含 `disable_irq_wake()`）、`cancel_delayed_work_sync()` 全部 5 個 work、釋放 GPIO 與 `data`。

## 11. ts_core 快取觸控驅動的指標

修正後上機測試時發現：ts_core 在載入時把觸控驅動（goodix 或 hynitron）的 `struct ts_device` 存進自己的 `device_used`，之後不再更新。觸控模組卸載後，`ts_core_set_vaild_tp(…, false)` 只清掉 `fiio_primary_modules` 裡的那一份，ts_core 的 `device_used` 仍指向已卸載的模組。msm_drm 每次開關螢幕都會呼叫 `is_gesture_wakeup()`，進而呼叫已釋放的 `get_gesture_enable()`，機器重開（實測：卸載 goodix 後按電源鍵亮屏，或重新載入 goodix 後關螢幕）。

**已修正（`236abe0`）**：ts_core 不再快取，每次都查目前有效的觸控驅動，並檢查 `get_gesture_enable` 是否存在。呼叫期間的鎖定見第 13 項。

## 12. cw221X 的唯讀屬性宣告成可寫

**開機即有**：`cw221X_fuel_gauge` 的 `cw_batt_id`、`cw_batt_capacity`、`cw_batt_soh` 用 `__ATTR(…, 0644, …_show, NULL)` 宣告，有寫入權限卻沒有 `store`。`fiio_attr` 建立檔案時，`device_create_file()` 對每個屬性各印一次 WARNING（每次開機 3 個，重新 bind `fiio_attr` 時也會再出現）。

**已修正（`1c4878d`）**：三個屬性改成 `0444`。修正後讀取的值不變。

## 13. 解除綁定、probe 失敗與並行時的問題

靜態審查找到的，只在解除綁定、probe 中途失敗，或兩個流程同時執行時才會出現。修正後的正常開機與功能測過，解除綁定沒有上機測過。

**已修正**，各模組的原廠問題與修正後的行為：

- **gw-fpga**
  - 原廠：probe 沒有設定 SPI drvdata，解除綁定時 remove 解參考空指標；remove 取消一個從未註冊的 regulator notifier，也沒有停止會自行重排的延遲工作、更新工作和工作佇列；三支電源 GPIO（`gpio,fpga_pwr_en` 等）從未釋放，還會讀寫、釋放申請失敗的 GPIO；probe 失敗時不釋放記憶體。
  - 修正：manager 註冊成功後設定 drvdata；remove 依序停止 notifier、sysfs、manager，取消兩個工作，銷毀佇列後釋放。只使用和釋放實際申請成功的 GPIO。DT 指定的 CS 無法設定時 probe 失敗，查詢 GPIO 得到 `-EPROBE_DEFER` 時 probe 延後。
- **fiio_sw_hold**
  - 原廠：remove 留下 IRQ、兩個延遲工作、GPIO 和配置的狀態，卸載後 IRQ 可能跳進已釋放的程式碼；probe 失敗時對 devm 管理的 input device 多呼叫一次 `input_unregister_device()`，也沒有清掉全域指標；導出的 `report_sw_hold_key_check()` 在驅動不存在時解參考空指標。
  - 修正：remove 依序停止 notifier、sysfs、IRQ，取消兩個工作，釋放 GPIO 和狀態並清掉全域指標。導出函式和 remove 共用一個 mutex，並先檢查驅動是否存在。
- **hynitron_touch**
  - 原廠：IRQ thread 會 `flush_workqueue()`，remove 卻先銷毀佇列才 `free_irq()`；IRQ 申請失敗時也會釋放它；韌體更新工作和回報工作在同一個佇列，更新以 `disable_irq()` 等 IRQ thread，IRQ thread 又 flush 該佇列，兩者可能互等。
  - 修正：remove 先取消 ts_core、HOLD 通知、sysfs 和除錯工具這些入口，等會重新 enable IRQ 的韌體更新、resume、ESD 工作結束，再釋放 IRQ（只在申請成功時），最後取消回報工作並銷毀佇列。韌體更新改排在 `system_long_wq`。
- **goodix_gt9xx_ts**
  - 原廠：probe 在 IRQ 或輪詢 timer 啟動後失敗時，直接釋放仍在使用的 `ts`；到模組退出才向 ts_core 撤銷自己，那時 `ts` 已釋放。
  - 修正：probe 失敗時先停止 IRQ 或 timer 再釋放；remove 一開始就撤銷。
- **ts_core 與觸控驅動的選擇**（登錄在 `fiio_primary_modules`）
  - 原廠：呼叫觸控驅動時沒有鎖，驅動可能同時被移除；兩個驅動同時 probe 可能都被選上；probe 失敗後選定仍保留，之後的 probe 都被拒絕；remove 沒有取消排程中的重試。
  - 修正：從取得驅動到呼叫結束都持有讀寫鎖（`ts_core_hold_vaild_tp`、`ts_core_release_vaild_tp`），切換驅動時取寫入鎖，所以 remove 會等進行中的呼叫結束。`try_to_ping()` 在寫入鎖內檢查並選定；probe 全部成功、呼叫 `ts_core_set_vaild_tp_ready()` 之後，ts_core 才會呼叫它；probe 失敗會撤銷選定，而且只有目前選定的驅動能撤銷自己。ts_core 的 remove 會取消重試。
- **msm_drm**
  - 原廠：在鎖外比較觸控模組裡的面板名稱，並持續使用 ts_core 的 "ts module" 資料，即使 ts_core 已卸載。
  - 修正（display-drivers 的 `0003` patch）：改呼叫 `fiio_primary_modules` 的 `ts_core_vaild_tp_is()`、`ts_core_gesture_wakeup()`，在鎖內完成。`fiio_primary_modules` 沒有這兩個符號時（原廠或舊的重建版），這個 msm_drm 不會載入，封裝檢查也會拒絕。
- **fiio_load**
  - 原廠：遍歷登錄清單執行 load_work 時沒有加鎖，`fiio_device_unregister()` 也不等正在執行的 load_work。
  - 修正：改呼叫 `fiio_device_load_all()`，在清單快照上逐一執行，執行前確認驅動仍在清單中，執行期間持有讀寫鎖；`fiio_device_unregister()` 會等它結束才返回。

這些模組的函式大小因此和原廠不同（1.1.1 改過的模組見 `results/fw-1.1.1.txt`）。

## 14. qseecom_dlkm 休眠時取消未初始化的工作

Qualcomm 的公開原始碼就有這個問題，重建版和原廠模組比對為 IDENTICAL。`qseecom_init_bus()` 只在 device tree 有 `qcom,support-bus-scaling` 時才初始化 `bw_scale_down_timer` 和 `bw_inactive_req_ws`，M21 沒有這個屬性；但 `qseecom_suspend()` 每次都會取消這兩者，所以每次休眠都在 `__flush_work()` 觸發一個 WARNING（2026-12-26 實測約 31 分鐘出現 98 次）。它不影響休眠，但每次都會印出 backtrace，沖掉 kernel log。

靜態審查另外發現：如果休眠時 `clk_access_cnt` 不為 0，`qseecom_resume()` 會對未初始化的 timer 呼叫 `mod_timer()`，觸發 `BUG_ON(!timer->function)`。實測沒有發生過。

**已修正（`patches/vendor/qcom/opensource/securemsm-kernel/0002`）**：和其他使用處一樣，先檢查 `support_bus_scaling`，沒有啟用就不碰這個 timer 和 work。休眠時關閉、喚醒時重新開啟時脈的流程不變。2026-12-26 上機測試：關螢幕約 10 分鐘進入休眠 25 次，WARNING 0 個，之後喚醒正常。

## 修正後的上機實測

修正版（`236abe0`）寫入 M21 測試：

- 開機：310 個模組全部載入，沒有 BUG/Oops、Unknown symbol 或版本錯誤。開機 WARNING 從 5 個減為 4 個：goodix 的 `Unbalanced enable for IRQ` 消失，其餘 4 個（cw221X 三個屬性 `cw_batt_id`、`cw_batt_capacity`、`cw_batt_soh` 有寫入權限卻沒有 `store`，以及 device link）和原廠相同。在 `fiio_attr` probe 之後才註冊的屬性會立刻建立檔案。
- 執行中卸載再載入（沒有用 `fiio_unload_fixup`）：

| 模組／操作 | 原廠版 | 修正版 |
|---|---|---|
| fiio_adc_debug_module | 卸載後隨機重開 | 連續卸載、載入兩輪正常，屬性檔隨之移除、恢復 |
| fiio_wakeup | 重新載入後一分鐘內重開 | 卸載、載入後 60–75 秒內沒有重開，wakeup source 清單正常 |
| fiio_externel_key | 卸載後幾秒內重開（第 10 項） | 卸載、載入，以及載入後 1 秒內卸載都正常，60 秒內沒有重開 |
| unbind／bind `fiio_attr` | 立刻重開 | 正常，unbind 後屬性檔全部移除，bind 後 79 個檔案全部恢復 |
| goodix_gt9xx_ts | 卸載後撥 HOLD 重開（第 1 項），亮屏重開（第 11 項） | 卸載期間撥 HOLD、開關螢幕都正常；重新載入後觸控、HOLD、休眠與喚醒正常 |

4.4mm 平衡耳機播放 FiiO Music 的 FLAC（24-bit／96 kHz）正常，DAC 以 96 kHz 輸出；插入時 log 印出 `headset is bal 4.4mm, , valid is balance`，第 9 項修正後字串正確。用 Google Files 播 24-bit／192 kHz 的 FLAC 時，AudioFlinger 以 192 kHz（float）輸出，DAC 也是 192 kHz。

重新 bind `fiio_attr` 時，cw221X 那三個屬性會再出現同樣的 WARNING（原廠的屬性定義問題，不影響功能；第 12 項已修正）。fusb302 等會被其他模組快取指標的模組（第 2 項）沒有測試。

## 開機 WARNING 全部消除（2026-12-04）

main 的一般版 kernel 5.15.223（`5.15.223-m21-android13-8-g59414d894462`）搭配原廠模組開機時有 6 個 WARNING：

| WARNING | 模組 | 處理 |
|---|---|---|
| `Unbalanced enable for IRQ` | goodix_gt9xx_ts | 第 4 項（`236abe0`） |
| `device_create_file` ×3 | fiio_underlay_modules（cw221X 的屬性） | 第 12 項（`1c4878d`） |
| `device_links_driver_bound` | msm_kgsl | `patches/vendor/qcom/opensource/graphics-kernel/0003` |
| `must wait for perf domains to be created` | sched_walt | `patches/kernel_platform/msm-kernel/0018` |

後兩個是 Qualcomm 模組的問題：

- **msm_kgsl**：`iommu_probe_user_context()` 在 GPU probe 期間，用受管理的 device link 把 GPU 連到 `gfx3d_user` context bank 裝置。這個裝置永遠沒有驅動綁定，連結一直停在 dormant，GPU 驅動綁定時 `device_links_driver_bound()` 就觸發 `WARN_ON`。這個連結只是為了排定系統休眠的順序，stateless 連結也能做到，所以改成 stateless，並在 `kgsl_iommu_close()` 和 probe 的錯誤路徑移除。
- **sched_walt**：`rebuild_sd_workfn()` 會一直重新排程自己，直到每顆 CPU 都有 energy model 的 perf domain。在 M21 上，建立 perf domain 的 cpufreq 驅動常常比較晚 probe，所以有些開機會印出 WARNING。等待本來就是設計好的流程，因此拿掉 `WARN_ONCE`。原廠模組的這個 WARNING 不是每次開機都出現。

用 `scripts/build-vendor-modules.sh` 重建一般版模組，再用 `scripts/mkimg.sh` 打包，把 vendor_dlkm、vendor_boot、vbmeta 寫入 M21；system_dlkm 維持原廠，boot 是 main 的一般版經 APatch 修補。結果：

- 開機 WARNING 0 個，沒有 BUG/Oops、Unknown symbol 或版本不符；310 個模組載入。
- kgsl 對 `gfx3d_user` 的 device link 狀態為 `not tracked`（stateless）；cw221X 三個屬性為 `-r--r--r--`，讀取正常。
- Wi-Fi、藍牙、充電、音訊、播放/暫停鍵、觸控、FiiO Music 播放 DSD、關螢幕後喚醒都正常，root 正常。

精簡版 kernel（main 的 `VARIANT=slim`，release 字串相同）也測過：同一套修正以 `SLIM=1` 重建，用 `SLIM=1 scripts/mkimg.sh` 打包，把 vendor_boot、vendor_dlkm、system_dlkm、vbmeta、boot 全部寫入。結果相同：開機 WARNING 0 個（2026-12-03 還沒修正的精簡版是 4 個），310 個模組載入，上述功能與 root 都正常。

## 在執行中替換的實測結果

這一節和下一節（開機時替換）都是修正前（和原廠行為相同的還原版）的實測結果；修正後的結果見上一節。

| 模組 | 結果 |
|---|---|
| goodix_gt9xx_ts | 可替換：需先取消 sw_hold notifier（第 1 項），HOLD、休眠、喚醒都正常 |
| lcd_id、fiio_gpio_debug_module、fiio_uart_debug_module、spi_test_driver | 可替換：需另外搬移 sysfs 屬性檔（第 3 項） |
| fiio_wakeup | 無法替換（第 6 項） |
| fiio_adc_debug_module | 無法替換（第 7 項） |
| fusb302 與其他電源、音訊模組 | 無法單獨替換（第 1、2、5 項） |

## 開機時替換（寫入 vendor_dlkm）的實測結果

vendor_dlkm 換入 31 個重建模組：goodix_gt9xx_ts、hynitron_touch、ts_core、lcd_id、fiio_gpio_key、fiio_externel_key、fiio_sw_hold、fiio_wakeup、fiio_config、led、fiio_snd_soc_dummy_dai、4 個除錯／測試模組，以及 fiio_primary_modules、fiio_underlay_modules、extcon-quec、gw-fpga、fpga_interface、fpga_audio_interface、cs43198、fiio_headset_jack、dac_core_module、anolog_board_m21、cw221X_fuel_gauge、fiio-charger-manager、sgm41510_charger、power_board_m21、fusb302、aw35615_whole。開機正常，310 個模組全部載入，開機 WARNING 與原廠模組相同；觸控、按鍵、HOLD、充電與充電 LED、USB 與充電器插拔、3.5mm 耳機播放與插拔都正常（4.4mm 平衡輸出這時未測，修正後才測，見「修正後的上機實測」）。

gpiolib-quectel、quectel_cci_driver、quectel_cci_test、q_check_kernel_client、aw95016 由 vendor_boot 載入，而且原廠 camera.ko 導入的 Quectel 符號 CRC 與重建版不同，所以這一階段保留原廠版（下方第二輪連同 camera.ko 一起替換）。

### 全部替換：第一輪（保留原廠 camera 與 Quectel 模組）

vendor_boot 換入 255 個、vendor_dlkm 換入 225 個重建模組，只保留原廠的 camera、mmrm_test_module、gpiolib-quectel、quectel_cci_driver、quectel_cci_test、aw95016。開機正常，310 個模組全部載入，沒有符號或版本錯誤，也沒有 probe 失敗；Wi‑Fi、藍牙、audio HAL 正常（其餘功能尚未逐項實測）。

第一次全部替換時卡在開機畫面，pstore 沒有記錄。以二分法逐批替換 vendor_boot 模組，找到原因是 pinctrl-khaje：公開原始碼把 GPIO 0–3、14–17 列為保留（高通參考設計給 TrustZone 用），原廠版不保留任何 GPIO，M21 在開機早期就要用到這些腳位。這個差異只在資料表裡，函式、字串、導出導入都相同，所以比對工具判為 IDENTICAL。`patches/kernel_platform/msm-kernel/0016` 把資料表改回原廠後，.text/.rodata/.data 與原廠逐 byte 相同，全部替換即可正常開機。

### 全部替換：第二輪（除了 mmrm_test_module 的全部重建模組）

vendor_boot 259 個、vendor_dlkm 226 個全部換成重建模組，只保留原廠的 mmrm_test_module（原始碼沒有公開），含 camera、Quectel 模組與 aw95016。先寫回原廠的 vendor_boot、vendor_dlkm、vbmeta，在同一個 5.15.220-m21 kernel 下收集原廠模組的開機 log 當基準，再寫入重建版比對：

- 開機正常，310 個模組全部載入，清單與原廠相同；開機 WARNING 5 個，位置與原廠相同；沒有 BUG/Oops、Unknown symbol 或版本不符。其餘差異只是 probe 順序與時序（deferred probe 重試次數、input 裝置編號）。
- 實測正常：觸控、音量與播放鍵、HOLD、3.5mm 播放、藍牙播放、USB 拔插與充電、桌面模式開關。這一輪沒測 4.4mm 平衡輸出，修正後才測（見「修正後的上機實測」）。未測：DSD 播放（2026-12-04 已測，見「開機 WARNING 全部消除」）；hynitron 觸控（測試機是 goodix，hynitron probe 時判定 `not this touchscreen`）。M21 沒有相機，camera.ko 只確認能載入。

第一次實測時，有線播放 96 kHz 以上會失敗（藍牙正常）：audio HAL 開 PCM 14（`MI2S-LPAIF_VA-RX-PRIMARY`）時 hw_params 回 EINVAL，播放器只能退回 48 kHz。在裝置上用 `agmplay` 播靜音 WAV 確認：原廠模組 44.1/48/96/192 kHz 都能開，重建版 96 kHz 以上都失敗。原因是這條 DAI link 上 `msm-stub-rx` 的取樣率：公開原始碼是 `SNDRV_PCM_RATE_8000_48000`，原廠 stub_dlkm 是 8–768 kHz 並多了 DSD 格式。差異只在資料區的 `snd_soc_dai_driver`，所以比對工具判為 IDENTICAL（和上面的 pinctrl-khaje 同類）。

之後把所有模組有名稱的 `.data`／`.rodata` 物件逐一和原廠比對，另外找到並修正：fiio_snd_soc_dummy_dai 的取樣率與 DSD 格式、power_board_m21 的 `is_had_dmode`（沒設時桌面模式完全不作用）、ts_core 的 `suppress_bind_attrs`、hynitron_touch 手勢按鍵表的 `KEY_F11`。修正後（audio-kernel `0005`）：`agmplay` 的 96/192 kHz 都能開；Apple Music 的 44.1/48/96 kHz 串流都以原取樣率送到 DAC（實際 192 kHz 的音源到修正後才播，見「修正後的上機實測」）；開啟桌面模式時停止充電、關閉後恢復充電（原廠模組沒有做同樣的測試，但 `is_had_dmode` 已和原廠相同）。
