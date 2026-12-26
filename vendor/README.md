# 原廠 vendor 模組的公開原始碼還原

FiiO M21 FW 1.1.0 共有 311 個 vendor 模組，FW 1.1.1 改了其中 6 個，重建模組已跟著更新（見「FW 1.1.1」一節）。其中 275 個屬於 Qualcomm（含上游 Linux 驅動），本目錄從 CodeLinaro 的公開原始碼重新建置這些模組，再逐一和原廠 `.ko` 比對；其餘 36 個 FiiO/Quectel 私有模組沒有公開原始碼，在 `fiio-modules/` 從原廠 binary 逆向還原。M21 的一般版 kernel 可以直接載入原廠模組（見 [../docs/M21-Kernel-Guide.md](../docs/M21-Kernel-Guide.md)），不一定要用這些模組；精簡版 kernel 則必須全部換成重建版（見「精簡版 kernel 的模組」）。重建模組也修正了原廠模組的 bug 和開機 WARNING（見 [BUGS.md](BUGS.md)）。這裡的用途是：

- 確認公開原始碼的哪些部分和原廠完全一致；
- 找出 FiiO/Quectel 修改過的部分；
- 日後若要修改或更新某個 Qualcomm 驅動，可以從一個已驗證的起點開始。

English: [README_EN.md](README_EN.md)

## 內容

| 路徑 | 內容 |
|---|---|
| `SOURCES` | 17 個 CodeLinaro 倉庫與釘選的 commit（格式 `路徑\|專案\|commit[\|tag]`；msm-kernel 另外釘選 tag，說明見檔頭） |
| `bengal-m21.config`、`bengal-m21-slim.config` | 疊加在 `gki_defconfig` + `vendor/bengal_GKI.config` 上的設定；後者只在 `SLIM=1` 時再疊加 |
| `modules/qcom-intree.list` | 218 個 msm-kernel 樹內模組 |
| `modules/qcom-techpack.list` | 57 個 techpack（外部模組）模組 |
| `modules/fiio-private.list` | 36 個原廠沒有公開原始碼的 FiiO/Quectel/第三方晶片模組（已在 `fiio-modules/` 還原） |
| `patches/kernel_platform/msm-kernel/` | 樹內模組的 patch：6 個上游 commit（0001–0006）＋ 10 個從原廠模組還原的 FiiO/Quectel 修改（0007–0016）＋ camera 需要的 Quectel 標頭（0017）＋ 消除開機 WARNING 的 WALT 修正（0018，見 BUGS.md）＋ FW 1.1.1 的 dwc3、USB 音訊卸載修改（0019–0020） |
| `patches/vendor/qcom/opensource/<techpack>/` | techpack 的 patch：audio-kernel、bt-kernel、camera-kernel、display-drivers、graphics-kernel、securemsm-kernel、wlan/qcacld-3.0（上游 commit／revert ＋ 還原的 FiiO／Quectel 修改；graphics-kernel 的 0003 和 securemsm-kernel 的 0002 分別消除開機和休眠時的 WARNING，見 BUGS.md） |
| `patches/extract-cert-openssl3.patch` | 讓 msm-kernel 的主機工具 `extract-cert` 能用 OpenSSL 3 建置 |
| `symvers/` | 外部模組導出的符號與 CRC（只有 ABI 中繼資料）：`fiio-private.symvers` 是 `fiio_primary_modules` 導出給 msm_drm 的 5 個符號；`quectel.symvers` 是 gpiolib-quectel、quectel_cci_driver 導出給 camera 的符號，`quectel-slim.symvers` 是精簡版用的 |
| `fiio-modules/` | 從原廠 binary 逆向還原的 FiiO 模組原始碼：`primary_modules/`（`fiio_primary_modules`，9 個 .c）、`test/`（4 個除錯／測試模組）、`extcon/`、`codecs/`、`input/`（按鍵、觸控、goodix gt9xx 與 hynitron 觸控、aw95016 GPIO 擴充晶片）、`usb/`（fusb302 與 aw35615 Type-C PD）、`misc/`、`leds/`、`underlay_modules/`、`fiio_config/`、`fpga/`（FPGA 載入與介面）、`board/`（類比板）、`power/`（電量計、充電 IC、電源板、charger manager）、`quectel/`（Quectel 的 gpio 層、CCI 橋接與測試、模組檢查）、`include/linux/`（Quectel 標頭，檔名與行號依原廠 camera.ko 的 DWARF）、`include/fiio/`（共用標頭，結構依原廠 DWARF），共 36 個模組 |
| `results/qcom-intree.txt`、`results/qcom-techpack.txt` | 比對結果（每個模組一行） |
| `results/fiio-modules.txt` | FiiO/Quectel 模組比對結果（每個模組一行） |
| `results/fw-1.1.1.txt` | FW 1.1.1 改過的 6 個模組與 1.1.1 原廠的比對結果 |
| `results/crc-verify.txt` | 換入重建模組後的 CRC 與載入順序驗證結果 |
| `BUGS.md` | 原廠模組的已知 bug、開機 WARNING 與修正內容 |
| `module-lists/` | FW 1.1.0 原廠（1.1.1 相同）vendor_boot、vendor_dlkm、system_dlkm 的 `modules.load` 與 `modules.blocklist`（見「模組載入清單與封鎖清單」） |
| `../scripts/fetch-vendor-sources.sh` | 依 `SOURCES` 抓取原始碼（shallow fetch，約 1.5 GB） |
| `../scripts/build-vendor-modules.sh` | 建置樹內模組（`kernel`）和 techpack（`techpacks`），預設 `all` |
| `../scripts/compare-vendor-modules.py` | 比對原廠與重建的模組 |
| `../scripts/mkimg.sh`、`../scripts/cpio-swap.py`、`../scripts/patch-vbmeta.py` | 把重建模組打包成 vendor_boot、vendor_dlkm、vbmeta 等映像（後兩支是 mkimg.sh 用的輔助程式，見「精簡版 kernel 的模組」） |
| `../scripts/module-firmware.py` | 建置時從原廠模組取出 FPGA bitstream 與觸控韌體，產生標頭（`extract`，不收錄在 repo）；打包前檢查重建模組裡的韌體和原廠相同（`check`） |
| `../scripts/prepare-stock-modules.sh`、`../scripts/verify-all-modules.py` | 從韌體取出原廠三個分區的模組；離線驗證 CRC 與載入順序 |

## 使用方式

需求與主 kernel 相同（WSL2/Linux、clang r450784e 在 `~/toolchains/clang-r450784e`），另外需要 `patch`；打包（`mkimg.sh`）還需要 e2fsprogs、`fakeroot`、`lz4`，以及 main 用的 mkbootimg 和 avbtool.py。工作目錄預設為 `~/m21-vendor`（可用 `VWORK` 改）。

```bash
scripts/fetch-vendor-sources.sh            # 抓取並 checkout 到釘選的 commit
scripts/build-vendor-modules.sh            # 樹內模組約 10 分鐘、techpack 約 5 分鐘（16 核）
scripts/compare-vendor-modules.py ~/m21-vendor/stock ~/m21-vendor/dist \
    --only vendor/modules/qcom-techpack.list --json cmp.json
```

`~/m21-vendor/stock` 是原廠模組，放在同一個目錄（用 `scripts/prepare-stock-modules.sh` 從韌體取出 vendor_boot、vendor_dlkm、system_dlkm 後合併）。

建置腳本的保護：

- **補丁**：從 `SOURCES` 釘選的 commit 加上 `patches/` 算出每個檔案應有的內容，只寫入不同的檔案。checkout 裡若有自己的修改、staged 變更或符號連結，會列出來並停止，不寫入任何檔案。
- **`TP_ONLY="audio kgsl"`**：只重編指定的 techpack（名稱見腳本裡的 `tp` 行）。每個 techpack 建置後會記下 variant 和輸入檔的指紋；要組成 dist 時，只要有任何一個和目前的原始碼不符，就列出來並停止，原有的 dist 不變。
- **`m21-dist.sha256`**：dist 的模組清單。`mkimg.sh` 只打包和清單完全相同的 dist，手動換過、加入或移除模組都會被拒絕。

比對方法：兩邊都用同一版 clang 建置，比較

- 函式符號與大小；
- 導出符號（`__ksymtab_`）；
- 未解析的導入符號；
- `.rodata` 字串。

clang 產生的 `.cfi`、`.llvm.N` 等編譯器符號不列入比較。字串裡的建置路徑只保留檔名。

這個比對看不到資料區的內容，例如 DAI 的取樣率或驅動結構裡的旗標，IDENTICAL 的模組資料表仍可能和原廠不同（例如下方的 pinctrl-khaje、msm-stub-rx）。因此另外用 `llvm-readelf` 把所有模組有名稱的 `.data`／`.rodata` 物件逐一和原廠比對，找到的差異都已修正，剩下的見「其他限制」。

| 判定 | 意思 |
|---|---|
| IDENTICAL | 函式與大小、導出、導入、字串全部相同 |
| CLOSE | ≥95% 函式大小相同，導出與導入相同（通常是內聯或編號差異） |
| DIFFERENT | 其他有建出來的模組 |
| MISSING | 原廠有，但沒有建出來 |

## 原始碼版本怎麼找出來的

- 原廠 vermagic 是 `5.15.41-gf7d0984aa5e2-dirty`。f7d0984aa5e2 不在任何公開倉庫中，是 FiiO/Quectel BSP 的 commit。
- 公開基準是 msm-5.15 的 tag `KERNEL.PLATFORM.2.0.r12-01500-kernel.0`（5fc62c1db11e，2023-03-29，分支 `kernel.lnx.5.15.r16-rel`，即 LA.VENDOR.13.2.1.R2 用的 R12 kernel platform）。
  - 依據：逐一建置候選 tag，比較完全相同的樹內模組數。r12-01500 有 206/218 相同（r1-08500 只有 192）。
  - 原廠另外帶了 r12-01500 之後的 6 個上游 commit（gcc-khaje SDCC floor ops、4 個 WALT commit、dwc3 core 標為 syscore 裝置 f4a82a39），以原作者資訊收在 `patches/`。
  - 其餘差異是 FiiO/Quectel 的修改：用反組譯比對還原成原始碼 patch，重建後與原廠一致（見下方）。
- 以下 techpack 取自 manifest `AU_LINUX_ANDROID_LA.VENDOR.13.2.0.R1.11.00.00.925.127`：securemsm、mmrm、wlan platform、fw-api、bt、dataipa、datarmnet、nfc。
- qcacld-3.0 與 qca-wifi-host-cmn：原廠模組內的版本字串是 `2.0.9.15N`，對應 `wlan-cld3.driver.lnx.2.0.9.r1-rel` 分支的「Release 2.0.9.15N」（cabc600，2023-01-17）；cmn 取 `wlan-cmn.driver.lnx.2.0.9.r1-rel` 上在它之前的最後一個 commit（509b149）。
- manifest 裡沒有的 techpack（audio、graphics、display、camera、video），取各分支在 2023-02-01 之前最新的 commit（`SOURCES` 內有註明分支）。
  - graphics 改釘 `aa5e1f9`（2023-01-16）：在分支歷史中逐一比對原廠有／沒有的符號選出。
  - 原廠沒有、但釘選版本有的上游 commit 用 revert patch 拿掉；原廠有、但釘選版本沒有的用 cherry-pick patch 補上（保留原作者）。

## 建置時的調整（都不改模組程式碼或 CRC）

- `bengal-m21.config`：
  - `CONFIG_FPGA=m`：原廠模組需要，但公開的 bengal 片段沒有。
  - 關閉 `MODULE_SIG` 與 `TRIM_UNUSED_KSYMS`。
  - `DEBUG_INFO_BTF` **必須保持開啟**。`DEBUG_INFO_BTF_MODULES` 會在 `struct module` 加入 `btf_data`、`btf_data_size`，關掉後約 8,800 個 KMI 符號的 CRC 會改變（包括 `module_layout`），模組就無法在 M21 kernel 上載入。
- 新版 pahole（≥1.22）會產生 5.15.41 的 `resolve_btfids` 讀不了的 BTF 類型（enum64、decl/type tag），錯誤是 `load BTF from vmlinux: Invalid argument`。腳本用一個 pahole 包裝程式，加上 `--skip_encoding_btf_enum64 --skip_encoding_btf_decl_tag --skip_encoding_btf_type_tag`。
- `KCFLAGS=-D__ANDROID_COMMON_KERNEL__`：和 Qualcomm 的 `build.config.common` 相同。qcacld 用這個巨集判斷 cfg80211 的 MLO API。
- 外部 techpack 的 Kbuild 用 tab 縮排指令，還有單獨的 `export`。GNU make ≥4.3/4.4 會把它們當成 recipe，或把 kbuild 巨集展開到環境中，導致錯誤或幾乎跑不完。腳本的 `untab()` 會：
  - 改成空白縮排；
  - 刪掉單獨的 `export`。audio 的每個子目錄都會自己 include `config/*.conf`，所以刪掉不影響結果。
- `mmrm-driver/test/`（mmrm_test_module）的原始碼沒有公開，只建置 driver。
- qcacld 以 `TARGET_BUILD_VARIANT=user` 和 `WLAN_CTRL_NAME=wlan` 建置，與原廠相同：user build 不含 crash inject、pktlog、TX descriptor 重複偵測等除錯功能；`WLAN_CTRL_NAME` 會加入 framework 用來開關 Wi-Fi 的 `qcwlanstate` 字元裝置。
- msm-kernel 的 `scripts/extract-cert.c` 套用 `vendor/patches/extract-cert-openssl3.patch`，讓主機工具能用 OpenSSL 3 建置。
- msm_drm 導入 FiiO 私有模組的 `fiio_device_register`、`fiio_device_get_data_by_name`，以及修正 bug 後多出的 `fiio_device_unregister`、`ts_core_vaild_tp_is`、`ts_core_gesture_wakeup`（原廠 msm_drm 沒有導入；後兩個只存在於重建的 `fiio_primary_modules`，CRC 取自重建結果）。建置時以 `KBUILD_EXTRA_SYMBOLS` 帶入 `symvers/fiio-private.symvers`，讓 msm_drm 記錄與 `fiio_primary_modules` 相同的 CRC。camera 同樣以 `symvers/quectel.symvers` 解析 gpiolib-quectel、quectel_cci_driver 的導入。
- `techpacks` 最後建置 `fiio-modules`（先複製到 `$VWORK/fiio-modules`，不在 repo 內建置）：36 個模組在同一次 Kbuild 中建置，其他模組直接從 `fiio_primary_modules` 解析導入。
- 還原模組的導出 CRC 除了下列例外都與原廠相同（`fiio_primary_modules` 46 個、fiio_config 8 個、fiio_underlay_modules 4 個、aw35615_whole 2 個，以及 fiio_sw_hold、cw221X_fuel_gauge、aw95016、quectel_cci_test 各 1 個）。例外是 gw-fpga 的 `fpga_ctrl_power_by_mode`（9 個中 8 個相同；原廠 fpga_audio_interface 導入它，所以重建的 gw-fpga 不能和原廠 fpga_audio_interface 混用），以及 gpiolib-quectel、quectel_cci_driver（見下方「限制」）。genksyms 的 CRC 會受各 .c 引入哪些標頭影響，所以各檔的 `#include` 是照 CRC 比對結果調整的（例如 `dac_dai.h` 用 `sound/asound.h` 而不是 `sound/pcm.h`）。

## 結果

| 類別 | 模組數 | IDENTICAL | CLOSE | DIFFERENT | MISSING |
|---|---:|---:|---:|---:|---:|
| msm-kernel 樹內 | 218 | 216 | 2 | 0 | 0 |
| techpack | 57 | 50 | 5 | 1 | 1 |
| 合計 Qualcomm | 275 | 266 (97%) | 7 | 1 | 1 |
| FiiO/Quectel 逆向還原（`fiio-modules/`） | 36 | 25 | 7 | 4 | 0 |

### 不一致的原因

**樹內模組的 FiiO/Quectel 修改（已還原，`patches/kernel_platform/msm-kernel/0007`–`0016`）**：

| 模組 | 修改 | 重建結果 |
|---|---|---|
| phy_msm_snps_hs | sysfs `ctrl`：讀寫 PHY 調校參數 `param_ovrd0..3`、重新初始化；vbus 電流 1000 mA | IDENTICAL |
| socinfo | `quec_get_image_*_version`，逐欄位解析 image version | CLOSE（1 個函式的編譯器排程不同，邏輯相同） |
| sdhci_msm | 只有 mmc0（eMMC）開 `MMC_CAP_AGGRESSIVE_PM` | IDENTICAL |
| msm_geni_serial | ttyHS0 以外的 UART 固定 115200 | IDENTICAL |
| qpnp_power_on | 按鍵事件一律印出 | IDENTICAL |
| pinctrl_spmi_gpio | probe 結尾延遲 100 ms | IDENTICAL |
| pinctrl_khaje | 不保留任何 GPIO（原始碼保留 0–3、14–17，M21 有用到）；qup0 只留 gpio0/1，cam_mclk、cci_i2c、pbs4、pbs5、adsp_ext、dac_calib21 群組清空 | IDENTICAL（.text/.rodata/.data 逐 byte 相同） |
| qcom_spmi_adc5 | 新增 PM6125 AMUX1/AMUX3 電壓通道 | IDENTICAL |
| snd_usb_audio_qmi | offload 串流固定 480 frames × 8 periods；設定 endpoint 前先選 altsetting | IDENTICAL |
| dwc3_msm | suspend 時在 `disable_irq_nosync()` 後再對 power event irq 呼叫一次 `disable_irq()` | IDENTICAL |

剩下 2 個 CLOSE：socinfo（`quec_get_image_version` 的錯誤分支排列順序不同，邏輯相同）、slimbus（函式全部相同，只有字串合併方式不同）。

**techpack 的修改（已還原，`patches/vendor/qcom/opensource/`）**：用 Ghidra 反編譯原廠模組（帶 DWARF），再對照反組譯與字串還原。

| techpack | patch | 重建結果 |
|---|---|---|
| audio-kernel | revert 82ba6ff（snd card standby 狀態）、revert 92a2717（ion free 加鎖）；FiiO：APM close-all 逾時時改用 `msm_audio_ion_free_fd_data()`，不 unmap ADSP 可能仍在用的 buffer；bengal machine driver 的 FiiO 音訊路由（PRI MI2S RX 接 `fiio_codec`、`qcom,mi2s-master` 時由 SoC 送出 I2S 時脈與 MCLK_2、`qcom,wcd-disabled`、外接喇叭 GPIO 與 `Ext_Spk_Switch` 控制項）；`msm-stub-rx` 播放支援 8–768 kHz 與 DSD_U16_LE／DSD_U32_LE（公開版只到 48 kHz，接 DAC 的 PRI MI2S RX 因此無法播 96 kHz 以上） | 26 個模組全部 IDENTICAL |
| securemsm-kernel | revert b5f2395（qseecom 32 位元 compat）；另有 0002：沒有啟用 bus scaling 時，休眠與喚醒不碰它的 timer 和 work，消除休眠時的 WARNING（原廠沒有，見 BUGS.md 第 14 項） | 全部 IDENTICAL（比對時還沒有 0002；加上後 qseecom_dlkm 為 CLOSE，只有休眠與喚醒兩個函式不同） |
| graphics-kernel | 上游 4d87657（deferred_destroy 空指標修正）、revert 085a050；另有 0003：device link 改為 stateless，消除開機 WARNING（原廠沒有，見 BUGS.md） | msm_kgsl CLOSE（只差 CFI jump table 的編號；比對時還沒有 0003） |
| qcacld-3.0 | 上游 5a1d5c8（無效頻道的 CSA 改為忽略）、f0b7c74（11BE AP 連線修正）；FiiO/Quectel：RSO stop timer 只在 HO_FAILED 或 RSO_STATUS 成功（notif_params 為 0）時停止並印出 log、漫遊事件 log 加印 notif_params、ROAMING_IN_PROG 時再收到 roam start 不視為錯誤、`read_mac_addr_from_mac_file` 預設改為 1（從 mac 檔讀取 MAC 位址） | qca_cld3_wlan CLOSE（只差 CFI jump table 的編號） |
| display-drivers | revert 5d6cec2（原廠仍保留這些錯誤 log）、revert a551760（原廠 rotator 不設 `DMA_ATTR_SKIP_CPU_SYNC`）；FiiO：in-cell 觸控面板的 `qcom,platform-tp-reset-gpio` 重置、手勢喚醒時關機不關 reset/disp_en、透過 `fiio_device_register` 取得觸控驅動的 `ts module` 資料 | msm_drm CLOSE（函式大小全部相同，只差 LTO 改名 static 函式的編號） |
| bt-kernel | FiiO：btfm_slim 加回原廠有、公開原始碼沒有的空函式 `btfm_slim_get_hwep_details` | bt_fm_slim IDENTICAL |
| camera-kernel | Quectel：camera.ko 內建一份 aw95016 GPIO 擴充驅動（compatible `awinic,aw95016_ex1`，debugfs `aw95016_ex1`，導出 `extern_gpio_config_ex1`）、`cci-register` 平台驅動（`quectel,cci-register-to-kernel`，把 CCI 讀寫函式註冊給 quectel_cci_driver）、`quec-gpio-custom1`／`enable-quectel-gpio-custom1` 經 gpiolib-quectel 控制的感測器 GPIO。依原廠 DWARF 結構與行號、反編譯還原；需要的 3 個 Quectel 標頭由 msm-kernel `0017` 加入，導入的 `quectel_*` 以 `symvers/quectel.symvers` 帶入 | camera DIFFERENT（1196/1240），見下方 |

camera 剩下的差異：11 個 cam_mem_mgr／cam_smmu 函式來自 camera-kernel 版本不同（原廠的版本較新：原廠導入 `dma_buf_get_flags`，重建版則多導入 `_find_first_bit`、`_find_next_bit`），另有 3 個函式（`aw95016_gpio_test_store`、`i2c_write_multi_byte`、`cam_soc_util_get_dt_properties`）只差編譯器排程。導出 CRC 71 個中 70 個相同，不同的 `cam_smmu_map_user_iova` 也是版本差異造成，原廠沒有其他模組導入它。

剩下 CLOSE 的模組都已逐一比對反組譯：

- ipam、msm_kgsl、qca_cld3_wlan：只差 CFI jump table 名稱裡的編號（`name.NNNN_jt`），大小全部相同。
- rmnet_core：所有函式大小相同，只是比對工具對同名 static 函式的計數方式造成。
- msm_drm：所有函式大小相同，只差 `_copy_from_user`、`readl` 這些 LTO 改名 static 函式的編號（例如 `.7118` 對 `.7119`）。

**MISSING**：`mmrm_test_module`，原始碼沒有公開。

### CRC 與載入驗證

把 310 個重建模組（Qualcomm 274 個＋FiiO 還原 36 個）換進原廠三個分區的完整結構（共 487 個檔案；有些模組同時在 vendor_boot 和 vendor_dlkm），再用 `scripts/verify-all-modules.py` 對照 5.15.220-m21 的 `vmlinux.symvers` 離線驗證（5.15.223 的 KMI 與它完全相同；5.15.227 移除 2 個導出、改變 73 個 CRC，都沒有模組使用）。結果在 `results/crc-verify.txt`：

- 原廠模組（基準）：PASS。
- 換入重建模組後：
  - **0 個 CRC 不符**，共解析 23,088 個 kernel 符號參照與 2,437 個模組間參照，沒有缺少版本記錄的導入。重建的 aw95016 導入重建版 gpiolib-quectel，記錄的是重建版的 CRC。
  - 載入順序檢查沒有錯誤。

這只是靜態的 ABI 與中繼資料檢查，不代表模組在硬體上能正常 probe 或運作。

### 限制

36 個 FiiO/Quectel 私有模組沒有公開原始碼，全部依 Ghidra 反編譯和原廠 DWARF 重寫（Quectel 4 個沒有 DWARF，只依反編譯和反組譯重寫，結構和標頭取自原廠 camera.ko 的 DWARF）。比對結果如下，括號內為「相同函式數／總函式數」。除了另外註明的，導出、導入與字串都和原廠相同。這些結果（以及 `results/` 裡的檔案）是修正 [BUGS.md](BUGS.md) 之前、和原廠行為相同的版本；修正後，有改到的模組函式大小會不同；`fiio_primary_modules` 多導出 `fiio_device_attribute_attach`／`_detach`、`fiio_device_load_all` 和 5 個 `ts_core_*` 函式（見 BUGS.md 第 13 項），msm_drm 多導入 `fiio_device_unregister`、`ts_core_vaild_tp_is`、`ts_core_gesture_wakeup`。

#### IDENTICAL（25 個）

| 模組 | 說明 |
|---|---|
| fiio_primary_modules | 共用模組：裝置／sysfs 屬性註冊、notifier、I2C／regmap 包裝、DAC 與觸控選擇工具 |
| fiio_adc_debug_module、fiio_gpio_debug_module、fiio_uart_debug_module、spi_test_driver | 除錯／測試模組。spi_test_driver 的原廠模組資訊沿用 AD7280A 驅動的作者與描述，照原樣保留 |
| extcon-quec、fiio_snd_soc_dummy_dai、fiio_gpio_key、fiio_sw_hold、fiio_externel_key、lcd_id、ts_core、fiio_wakeup、led、fiio_underlay_modules、fiio_config | fiio_externel_key 是外接按鍵配件；fiio_config 記錄 fiioconfig 分區的設定 |
| fpga_interface、fpga_audio_interface、cs43198、fiio_headset_jack、anolog_board_m21 | 音訊鏈；anolog_board_m21 是音訊類比板 |
| gpiolib-quectel | GPIO 擴充晶片的統一 gpio 編號與 debugfs `quectel-gpio` |
| quectel_cci_driver | 讓 camera.ko 註冊 CCI 讀寫函式，供其他驅動使用 |
| quectel_cci_test | CCI 與 aw95016 gpio 的 debugfs 測試 |
| q_check_kernel_client | 透過 127.0.0.1:9083 對 modem 服務送 AT 指令，檢查 NV 資料或隨機數算出的檢查碼 |

#### CLOSE（7 個）

| 模組 | 基礎 | 差異 |
|---|---|---|
| gw-fpga | — | Gowin FPGA 載入器；邏輯相同，只差少數函式的分支排列或暫存器配置 |
| dac_core_module（65/67） | — | 同上 |
| cw221X_fuel_gauge（21/22） | — | 電量計；導出的 `extern_get_cap` CRC 相同 |
| fiio-charger-manager（51/53） | — | 結構位移差 8（見下方 power_supply 標頭） |
| aw95016（46/48） | 原廠 camera.ko 內 aw95016.c 的 DWARF | Awinic 16 路 I2C GPIO 擴充，兩顆晶片（chip_index 2 為 ex2，其餘為 ex3）向 gpiolib-quectel 註冊腳位，debugfs `aw95016_ex2`／`aw95016_ex3`。只差兩個 debugfs 測試函式的暫存器配置；`extern_gpio_config` CRC 相同 |
| fusb302（29/30） | Rockchip `drivers/mfd/fusb302.c` f6c3b58（2020-12，加入 sink cap 之前；原廠 DWARF 行號與此版一致） | 只差大幅內聯的 `fusb302_work_func`：呼叫相同，大多是暫存器配置；PD sink request 那段指令也不同，但以 UFP 連上後不進 PD，平常不會執行 |
| goodix_gt9xx_ts（76/78） | Goodix gt9xx_driver_android V2.8.1（gt9xx_update.c、goodix_tool.c 與上游逐行相同） | 只差 `gtp_get_fw_info` 的暫存器配置（8 bytes） |

#### DIFFERENT（4 個）

| 模組 | 基礎 | 差異 |
|---|---|---|
| sgm41510_charger（31/33） | — | 充電 IC；只差 `sgm41510_power_supply_init`、`sgm41510_usb_supply_init`，原因是下方的 power_supply 標頭差異 |
| power_board_m21（35/37） | — | 電源板；只差 `power_board_compensated_battery_temperature`（電池溫度補償的程式結構未能完全還原）和 `power_board_uac_charging_disabled`（只差 1 個指令：原廠沒有合併兩個相同的 printk） |
| hynitron_touch（196/220） | Hynitron 公開驅動 V2.21，補到原廠 V2.25 20260320；cst76xx、cst840u 由 cst66xx 改寫，cst923xx 由 cst92xx 改寫並加上 93xx 分頁寫入與晶片表 | 主要是暫存器與堆疊配置、內聯（cst8xxT 的 `set_workmode` 內聯進 init／resum）；cst840u／cst76xx `set_workmode` 的迴圈展開已對齊 |
| aw35615_whole（279/342） | Awinic AW35615 Linux 驅動 v1.7.4（GPL-2.0，移植自 onsemi FUSB30x PD 堆疊），改回原廠 V1.1.0 | 主要是內聯（原廠把計時器等函式內聯進呼叫端）和暫存器配置，約 900 bytes；比對工具列出的字串差異只是 .rodata 裡的跳躍表位元組。2 個導出 CRC 相同 |

#### FiiO 修改重點

- **fusb302**：暫存器存取改用 `fiio_regmap_*`、拿掉 VBUS_EN extcon、充電協定 `charger_protocol_qti module`（power role、VBUS 狀態、cc-only 模式切換）、角色切換時保留 VBUS（`preserve_vbus`）、插拔與 OTG 透過 notifier 通知、sysfs `cc_state`、以 UFP 連上後不進入 PD sink 協商（只清除 `work_continue`，PD 程式碼仍保留；FiiO 的 PD 請求本來也固定為 5V/3A）。
- **goodix_gt9xx_ts**：ts_core 註冊（`try_to_ping`，探測失敗時延後重試）、6 個按鍵、`inversion-x`、依 version id 選 `goodix,cfg-data-bk%d`／`goodix,cfg-data%d`、hold 開關時丟棄觸控事件、sysfs `gt9xx_gesture_enable`、改由 ts_core 呼叫 suspend／resume（沒有 PM ops）。
- **hynitron_touch**：cst36xxes、cst8xxT 與核心、sysfs（`hynselftest`）、手勢依原廠修正（手勢按鍵表最後多一個 `KEY_F11`）。`MODULE_IMPORT_NS(VFS_internal_...)` 是 ACK 5.15 帶命名空間的 `kernel_read` 需要的，原廠模組沒有；main 的補丁 0002 已拿掉這個命名空間，保留它可以在未修改的 ACK 上載入。
- **aw35615_whole**：拿掉 v1.7.4 新增的延伸訊息（電池容量／狀態、製造商資訊、sink cap ext、revision、source info）、VBUS-only 模式、計時器與 DPM 的 NULL 檢查和多出的 log；加回原廠的振盪器校正 `ProtocolTrimOscFun`、121 項的 PE 狀態名稱表與導出的 `aw_request_pr_swap`／`aw_request_dr_swap`。Port、PortConfig 等結構依原廠 DWARF，Type-C 與 PD 狀態機依反編譯調整。
- **資料區比對後的修正**：fiio_snd_soc_dummy_dai 的取樣率上限改為 768 kHz 並加上 DSD 格式；power_board_m21 的 `is_had_dmode` 設為 true（沒設時 charger manager 完全不處理桌面模式）；ts_core 的平台驅動設 `suppress_bind_attrs`。這些只改資料，函式比對結果不變。

#### 其他限制

- **power_supply 標頭**：原廠 kernel 的 `enum power_supply_property` 在 68 插入 `POWER_SUPPLY_PROP_CHARGING_ENABLED`，之後的值都比 GKI 大 1，`include/fiio/fiio_power_supply.h` 用原廠的編號。原廠的 `struct power_supply_config`（0x30）和 `struct power_supply_desc`（0x60）沒有 `ANDROID_KABI_RESERVE`，GKI 版各多 8 位元組，所以 charger manager 結構在 0x478 之後的位移都差 8，`fiio_charger_manager_probe` 也大 12 位元組。這是 kernel 標頭的差異，模組端無法修正。
- **資料區剩下的差異**：power_supply_desc 的大小（同上，標頭差異）；qca_cld3_wlan 的 `wlan_hdd_wifi_config_policy` 原廠 82 項、重建版 87 項，使用它的 `SET_WIFI_CONFIGURATION`、`GET_WIFI_CONFIGURATION`（subcmd 74、75）的 `maxattr` 也是 81 對 86（重建版的 `qca_vendor.h` 屬性較多，只是多接受 5 個設定屬性）。hynitron_touch 不同晶片檔裡同名的 static 表（`fw_module`、`hyn_xx_fw`）只是編譯器編號順序不同，內容相同。
- **韌體不收錄**：gw-fpga 的 FPGA bitstream 和 hynitron_touch 的觸控韌體都不在本 repo，建置時由 `scripts/module-firmware.py` 從原廠模組取出並產生標頭；找不到原廠模組時改用全零的資料建置（只能用於比對，`mkimg.sh` 會拒絕打包）。
- **Quectel 導出 CRC**（camera.ko 導入這些符號，所以重建的 Quectel 模組不能和原廠 camera.ko 混用；重建的 camera.ko 記錄的是重建版的 CRC，要一起替換）：

  | 模組 | 相同 | 說明 |
  |---|---|---|
  | q_check_kernel_client | — | 原廠 genksyms 沒有為 `quectel_kernel_model_check` 產生 CRC（`__crc_` 是未定義的 weak 符號），重建版用 `#ifndef __GENKSYMS__` 重現 |
  | gpiolib-quectel | 9/11 | gpio 參數寫成 `unsigned`，`irq_func` 是 `void (*)(unsigned, void *)`。`quectel_get_named_gpio`、`quectel_gpio_register_dev` 不同，兩者都會展開 `struct device_node`，推測原廠 kernel 在這條型別鏈上和 GKI 不同 |
  | quectel_cci_driver | 2/9 | `quectel_cci_load_result`，以及用 `typedef int (*subdev_probe)(void *)` 的 `quectel_cci_register_subdev`。另外 7 個含 camera 型別，原廠 Quectel 標頭應該自帶一份，內容無法從 binary 還原 |
  | quectel_cci_test | 1/1 | `quectel_cci_test_func` |


## 模組載入清單與封鎖清單

`module-lists/` 收錄 FW 1.1.0 原廠的載入清單與封鎖清單（只有文字清單，不含模組）。vendor_dlkm、system_dlkm 的從 M21 取出，vendor_boot 的從韌體的 vendor_boot ramdisk 取出。

| 檔案 | 內容 | 用途 |
|---|---|---|
| `vendor_boot/modules.load` | 87 行，84 個模組 | first-stage init 依序載入，任何一個失敗就中止開機 |
| `vendor_boot/modules.load.recovery` | 261 行，257 個模組 | 開進 recovery 時改用這份 |
| `vendor_boot/modules.blocklist` | 60 筆，59 個模組 | 和 vendor_dlkm 的封鎖清單完全相同 |
| `vendor_dlkm/modules.load` | 260 行，227 個模組 | 第二階段由 `vendor_modprobe.sh` 載入，第一個（`msm_sysstats.ko`）必須成功，其餘平行載入 |
| `vendor_dlkm/modules.blocklist` | 60 筆，59 個模組 | 載入前先依此過濾 |
| `vendor_dlkm/system_dlkm.modules.blocklist` | 0 筆 | 只有授權註解 |
| `system_dlkm/modules.load` | 2 行 | zsmalloc、zram，由 `system_dlkm_modprobe.sh` 載入 |

載入流程見 [../docs/M21-Kernel-Guide.md](../docs/M21-Kernel-Guide.md) 第 2.2 節。

- **封鎖清單**：59 個模組裡，M21 上實際存在的只有 `mmrm_test_module`（vendor_dlkm `modules.load` 第 243 行），所以它雖然在載入清單上，開機時從來不會載入。其餘 58 個（tuner、CAN、vsock、lkdtm、torture 測試等 GKI 通用模組）三個分區都沒有。`dummy_hcd` 列了兩次。
- **重複的行**：vendor_boot 的 `qcom_cpufreq_hw`、`qrng_dlkm`、`qseecom_dlkm` 各列兩次；vendor_dlkm 有 33 行重複，大多是音訊模組（`q6_dlkm`、`machine_dlkm` 等）。`qrng_dlkm`、`qseecom_dlkm` 同時列在兩個分區的清單。實測開機不受影響，已載入的模組不會再載一次。
- **不在 vendor_boot 清單的模組**：vendor_boot 的 `tz_log_dlkm.ko` 不在 vendor_boot 的兩份清單裡，實際由 vendor_dlkm 的 `modules.load`（第 196、245 行）載入 vendor_dlkm 的那一份。
- **重建模組沿用這些清單**：重建模組的檔名和原廠相同，換入時不用改清單；寫入 M21 的 vendor_dlkm 清單和原廠逐 byte 相同。
- **升級 kernel 時**：`mmrm_test_module` 沒有原始碼，KMI 改變後就無法載入，但它本來就被封鎖，不影響開機。要注意的是 vendor_boot 清單裡的模組不能載入失敗，vendor_dlkm 清單的第一個模組也必須成功。

## FW 1.1.1

1.1.1 的 311 個 vendor 模組裡，305 個在 `scripts/compare-vendor-modules.py` 比對的項目（函式名稱與大小、導出、導入、字串）上和 1.1.0 相同；檔案本身並不逐 byte 相同（至少 vermagic 裡的 kernel 版本字串不同，例如 `gf7d0984aa5e2` 對 `g41a5566ef7b6`）。載入清單與封鎖清單兩版相同；改過的 6 個已在這裡依 1.1.1 原廠模組還原。所以重建模組現在對應 FW 1.1.1，上面「結果」一節的其他數字仍是和 1.1.0 比對的結果（其餘 305 個兩版相同）。

| 模組 | 1.1.1 的改動 | 還原在 | 和 1.1.1 原廠比對 |
|---|---|---|---|
| dwc3_msm | USB 裝置模式的 gadget 含 UAC2（M21 當 USB DAC）時，IRQ thread 維持 SCHED_FIFO，不再降成 SCHED_NORMAL | `patches/kernel_platform/msm-kernel/0019` | IDENTICAL |
| snd_usb_audio_qmi | 新增一個模組層級的 mutex，串起 USB 拔插、QMI 串流請求和斷線處理；拔除中的音效卡拒絕新串流；停止串流前確認介面還在；`enable_audio_stream()` 出錯時關閉 endpoint 並釋放 autosuspend | `patches/kernel_platform/msm-kernel/0020` | 36/40：只差暫存器配置，以及原廠沒有內聯 `kref_get`、`set_bit` |
| fiio-charger-manager | `send_charge_type_store` 送出 `USB_PLUG=ON` 前先記錄插入狀態，避免重複通知 | `fiio-modules/power/` | 50/53：`send_charge_type_store` 相同；其餘差異和 1.1.0 相同（標頭位移，以及 BUGS.md 的修正） |
| fiio_gpio_key | 多了三則按鍵事件 log | `fiio-modules/input/keyboard/` | 8/9：只差 BUGS.md 修正的 remove |
| goodix_gt9xx_ts | I2C 讀寫、doze、手勢的錯誤訊息改成限速並帶更多資訊；suspend/resume 檢查 irq wake 的回傳值 | `fiio-modules/input/touchscreen/goodix_gt9xx_v281_fiio/` | 71/78：BUGS.md 的修正，加上 1.1.0 已知的 `gtp_get_fw_info` |
| hynitron_touch | 註冊 HOLD 開關通知（`notifier_sw_hold`）：鎖住時放開所有觸點和按鍵、丟棄觸控回報；suspend 放開觸點時加鎖 | `fiio-modules/input/touchscreen/hynitron_cst/` | 196/221（1.1.0 時 196/220）：其餘差異和 1.1.0 相同，加上 BUGS.md 第 13 項的 remove 修正 |

完整結果在 `results/fw-1.1.1.txt`。1.1.1 的 kernel 還改了 FiiO 自己加的 USB 音訊 gadget 程式（`u_audio_iso_complete`），ACK 沒有這段，見 main 的指南 2.4 節。

## 精簡版 kernel 的模組

main 的精簡版（`VARIANT=slim scripts/build.sh`，見 main 的 README）會改變約 9,800 個 KMI 符號的 CRC，原廠模組都無法載入，必須全部換成重建版：

```bash
SLIM=1 scripts/build-vendor-modules.sh     # 輸出到 ~/m21-vendor/{out,dist}-slim
```

- `SLIM=1` 會在 `bengal-m21.config` 之後再合併 `vendor/bengal-m21-slim.config`。這個檔案是產生出來的：main 一般版與精簡版 `.config` 的差異（150 個關閉的選項），加上 `CONFIG_LRU_GEN_ENABLED=y`。fragment 改了就要重新產生，指令寫在檔頭。
- camera.ko 改用 `vendor/symvers/quectel-slim.symvers`：gpiolib-quectel 的兩個導出 CRC 隨 KMI 改變。
- system_dlkm 的 `zram.ko`、`zsmalloc.ko` 是 GKI 模組，`mkimg.sh` 會從 main 的精簡版建置（`KOUT`）取用，打包前要先在 main 的 repo 目錄建好（clang 要在 `PATH` 裡；少了 `BRANCH` 和 `KMI_GENERATION`，版本字串會缺 `-android13-8`）：

  ```bash
  . ./UPSTREAM
  make -C ~/kernel-common O=~/out-m21-slim ARCH=arm64 LLVM=1 BRANCH=$UPSTREAM_BRANCH KMI_GENERATION=$KMI_GENERATION -j$(nproc) modules
  ```

- `mmrm_test_module` 沒有原始碼，無法重建；它本來就被封鎖，不影響開機。
- `SLIM=1 scripts/mkimg.sh` 打包五個映像到 `~/m21-vendor/images-slim`，輸出前會用 `verify-all-modules.py` 對精簡版的 `vmlinux.symvers` 驗證：
  - vendor_dlkm、system_dlkm、vendor_boot：原廠內容，模組換成重建版並 strip debug info。
  - vbmeta：原廠 vbmeta，換掉上面三個分區的描述子。簽章因此失效，只有已解鎖的 bootloader 會接受。
  - boot：由精簡版 Image 打包。

  `FW` 指向哪一版韌體，映像就以那一版為底（例如 `FW=~/m21-fw-1.1.1`）。`KOUT` 指向精簡版＋KernelSU 的建置（`~/out-m21-slim-ksu`）時，boot 就是那個 kernel；KernelSU 不改變 CRC，模組相同。

  大小、salt、UUID、SELinux 標籤和 mkbootimg 參數都在執行時從原廠映像讀取，repo 裡不放韌體內容。這個腳本不會寫入裝置；五個映像要在 fastbootd（`adb reboot fastboot`）一起寫入。

  不加 `SLIM=1` 時，`scripts/mkimg.sh` 為一般版 kernel 打包 `~/m21-vendor/dist` 的模組，只輸出 vendor_dlkm、vendor_boot、vbmeta 到 `~/m21-vendor/images`。system_dlkm 和 boot 維持原狀（原廠 system_dlkm、main 的 boot），用來換上修正過的模組（見 [BUGS.md](BUGS.md)）。

## 實機測試

| 日期 | kernel | 模組 | 結果 |
|---|---|---|---|
| 2026-12-03 | 精簡版 | 精簡版重建模組 | 310 個模組載入；Wi-Fi、藍牙、USB、音訊、觸控與媒體鍵正常 |
| 2026-12-04 | 5.15.223，一般版與精簡版 | 含開機 WARNING 修正（`1c4878d`） | 開機 WARNING 0 個；FiiO Music 播放 DSD、關螢幕後喚醒也正常 |
| 2026-12-05 | 精簡版＋內建 KernelSU（只換 boot） | 同上 | 310 個模組載入，開機 WARNING 0 個，功能正常 |
| 2026-12-12、12-24 | 5.15.223，精簡版＋內建 KernelSU | FW 1.1.1 重建模組 | USB DAC 模式接 Windows 能播放並切換取樣率；外接 USB DAC（FiiO KA15）能播放 |
| 2026-12-26 | 5.15.227，精簡版＋內建 KernelSU | 為 5.15.227 重編的 FW 1.1.1 模組（含 `595baaf` 為止的修正） | 310 個模組載入，開機 WARNING 0 個；觸控、按鍵、HOLD、耳機輸出（含 DSD）、USB DAC 模式、藍牙、Wi-Fi、充電與關螢幕後喚醒正常。深層休眠正常，但每次休眠有一個 `qseecom_dlkm` 的 WARNING（[BUGS.md](BUGS.md) 第 14 項）；同一天換上修正後的模組，休眠 25 次 WARNING 0 個 |

除了 `mmrm_test_module`，寫入的都是重建模組（vendor_boot 259 個、vendor_dlkm 226 個）。更早的逐批替換、執行中卸載和 bug 修正的測試方法與結果見 [BUGS.md](BUGS.md)。

**還沒測過**：hynitron 觸控，包括 HOLD 鎖定（測試機用的是 goodix）；充電模式切換；BUGS.md 第 13 項修正之後的模組卸載。M21 沒有相機，camera.ko 只確認能載入。

還原的 FiiO 修改是依反編譯結果重寫的。寫進裝置前務必備份原廠分區，風險自負。
