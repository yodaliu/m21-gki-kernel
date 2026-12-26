# FiiO M21 GKI kernel

A custom kernel for the FiiO M21 (Snapdragon 680 / SM6225, FW 1.1.0 and 1.1.1, Android 13), built from Google's Android Common Kernel `android13-5.15`. It loads all of the stock vendor modules unmodified. English: [README_EN.md](README_EN.md)

這個 repo 為 FiiO M21 建置自訂 kernel。M21 是 FiiO 的 Android 隨身音樂播放器（Snapdragon 680 / SM6225，Android 13）。kernel 從 Google 的 Android Common Kernel（ACK）`android13-5.15` 建置，可以直接替換原廠 boot 分區裡的 kernel，原廠的全部驅動模組不需修改就能照常載入。完整的建置步驟、原理與除錯紀錄見 [docs/M21-Kernel-Guide.md](docs/M21-Kernel-Guide.md)。

## 背景

- **GKI**：Android 13 裝置的 kernel 分成兩部分：通用 kernel 映像（boot 分區）和廠商的驅動模組（vendor_boot、vendor_dlkm、system_dlkm 分區裡的 `.ko`）。只要 kernel 對模組提供的介面不變，就能只換 boot 分區，原廠模組照樣載入。
- **KMI 與 CRC**：kernel 對模組提供的符號介面叫 KMI。每個導出符號都有一個由型別算出來的 CRC，模組載入時會比對，不符就拒絕載入。本專案每次建置都和 `kmi/` 的參考檔比對，確保 CRC 不變。
- **原廠 kernel**：FiiO 的 kernel 是 ACK 5.15.41 加上 FiiO 的修改，原始碼沒有公開。本專案改用較新的公開 ACK，用補丁補回 FiiO 在 kernel 本體的修改（按鍵、USB DAC 模式、外接 USB DAC 等，清單見指南 2.5 節），並在 config 開啟原廠實際內建、但 config 沒有顯示的驅動（`i2c-gpio`、NTFS）。原因見指南第 2、8 節。
- **分支**：`main` 是 kernel、腳本和文件；`vendor-modules` 從公開原始碼重建原廠模組，精簡版 kernel 需要用到（見「精簡版」）。

## 開始之前

- **風險**：寫入 boot 分區可能讓裝置開不了機。需要已解鎖的 bootloader，並會用 adb 和 fastboot。務必先暫啟（`fastboot boot`，只載入 RAM）確認正常，寫入前先備份原本的 boot 分區；還原步驟見指南 7.6 節。
- **支援的韌體**：FW 1.1.0 和 1.1.1。其他版本要先用該版韌體重做模組驗證（指南第 4、6 節）。
- **沒有預先編好的映像**：要自己建置。GitHub Actions 的產物只用來檢查建置（見「建置」），不能拿來刷機。
- **從哪裡讀起**：
  - 想建置並刷入：本頁的「需求」「建置」「開機與寫入」，每一步的細節見指南第 3–7 節。
  - 想了解為什麼要這樣改：指南第 2 節（裝置與原廠的事實）和第 8 節（除錯紀錄）。
  - 要維護或升級：本頁的「跟進上游」。

## 內容

| 路徑 | 內容 |
|---|---|
| `UPSTREAM` | 上游的 URL、分支、commit、版本、KMI generation、`LOCALVERSION`，以及內建 KernelSU 的版本 |
| `patches/` | 套用在上游 commit 上的補丁（`git format-patch` 格式；各補丁的內容見指南第 5 節；0004 是選用的 KernelSU 掛勾，見「內建 KernelSU」） |
| `config/m21.config` | 完整的 kernel config：原廠 config，加上 `CONFIG_I2C_GPIO=y`、`CONFIG_NTFS_FS=y`（唯讀）與 `CONFIG_QUECTEL_DEVINFO=y`，並關閉 `MODULE_SIG` 與 `TRIM_UNUSED_KSYMS` |
| `config/m21-slim.fragment` | 選用的精簡版設定，套在 `m21.config` 上（見「精簡版」） |
| `kmi/vmlinux.symvers` | KMI 參考檔：每次建置都和它比對，CRC 與命名空間都不能改變 |
| `kmi/vmlinux-slim.symvers` | 精簡版的 KMI 參考檔 |
| `scripts/build.sh` | 檢查環境、套用補丁、建置 `Image`，並做 KMI 比對 |
| `scripts/check-kmi.py` | 和參考檔比對 `vmlinux.symvers` 的 CRC、命名空間與導出（`build.sh` 會自動執行） |
| `scripts/pack.sh` | 依原廠參數打包成 boot.img（header v4，附 AVB footer） |
| `scripts/prepare-stock-modules.sh` | 從原廠韌體取出 vendor_boot、vendor_dlkm、system_dlkm 的模組 |
| `scripts/verify-all-modules.py` | 離線驗證全部原廠模組的相容性（CRC、未解析、重複導出、命名空間、載入順序） |
| `scripts/test_verify_all_modules.py` | `verify-all-modules.py` 的單元測試（`cd scripts && python3 -m unittest test_verify_all_modules`） |
| `scripts/test-patch-sims.sh`、`scripts/sim/` | 0003（HOLD、喚醒按鍵）與 0005（USB DAC uevent）FiiO 邏輯的主機回歸測試：從已套用補丁的原始碼樹取出函式，配合替代的 kernel API 執行（`SRC=<ACK 樹> scripts/test-patch-sims.sh`） |
| `.github/workflows/build.yml` | GitHub Actions：自動建置四種組合並做 KMI 比對（見「建置」） |
| `scripts/check-upstream.sh` | 檢查 ACK 和 KernelSU 有沒有比 `UPSTREAM` 更新的版本（`.github/workflows/upstream-check.yml` 每週執行） |
| `scripts/update-upstream.sh` | 把補丁搬到新的上游 tag 或 commit 上，並更新 `UPSTREAM`、`patches/` 和 config |
| `vendor/`、`scripts/{fetch,build,compare}-vendor-*`、`scripts/mkimg.sh` | 從 CodeLinaro 公開原始碼重建 Qualcomm 的 vendor 模組（msm-kernel 樹內 + techpack），並和原廠比對：275 個中有 266 個完全相同；另從原廠 binary 逆向還原全部 36 個 FiiO/Quectel 私有模組（見 [vendor/README.md](vendor/README.md)） |
| `ksu-modules/m21-deep-idle/` | 選用的 KernelSU 模組：重新開啟原廠關掉的 CPU 深度省電（見「CPU 深度省電」） |
| `ksu-modules/m21-uac-fix/` | 選用的 KernelSU 模組：修正切到 USB DAC 模式後電腦認不到 M21 的問題（見「USB DAC 模式」） |

## 需求

- Linux 或 WSL2，並安裝 `git make bc bison flex perl python3 openssl-devel elfutils-libelf-devel dwarves cpio lz4 kmod`（套件名稱以 Fedora／CentOS 為例）。
- AOSP prebuilt clang **r450784e**，放在 `~/toolchains/clang-r450784e`（下載方式見指南第 3 節）。
- AOSP 的 [mkbootimg](https://android.googlesource.com/platform/system/tools/mkbootimg) 和 [avbtool.py](https://android.googlesource.com/platform/external/avb)，預設路徑為 `~/tools/`。
- [Android platform-tools](https://developer.android.com/tools/releases/platform-tools)（adb、fastboot），用來暫啟和寫入。用 WSL2 時要在 Windows 端執行，因為 WSL2 預設看不到 USB 裝置。
- 原廠 FW 1.1.1（或 1.1.0）的 `payload.bin`，以及從中解出的映像，放在 `~/m21-fw/`（見指南第 4 節）。只有驗證模組時需要。1.1.1 和 1.1.0 的差異見指南 2.4 節。

## 建置

```bash
. ./UPSTREAM
git init -q ~/kernel-common && git -C ~/kernel-common remote add origin "$UPSTREAM_URL"
git -C ~/kernel-common fetch --depth 1 origin "$UPSTREAM_COMMIT"
git -C ~/kernel-common switch -q -c m21 FETCH_HEAD

scripts/build.sh                     # 套用補丁、建置，並和 kmi/ 比對（16 核約 12 分鐘）
scripts/prepare-stock-modules.sh     # 選用：準備原廠模組
sudo python3 scripts/verify-all-modules.py --kernel-config ~/out-m21/.config ~/out-m21/vmlinux.symvers
scripts/pack.sh                      # 產生 dist/M21-boot-<release>.img
```

路徑可以用環境變數覆寫：`SRC`、`OUT`、`CLANG`、`DIST`、`FW`、`MKBOOTIMG_DIR`、`AVBTOOL`。

每次 push 到 main 或 pull request（只改文件或 `ksu-modules/` 時除外），GitHub Actions 會用同一個 `scripts/build.sh` 建置一般版、精簡版，以及兩者各自內建 KernelSU 的版本，共四個 job，各自做 KMI 比對並用 `scripts/pack.sh` 打包。Image、boot.img、`vmlinux.symvers` 和建置日誌放在該次執行的 Artifacts（保留 14 天）。CI 用 `LTO=thin`（ThinLTO）建置：正式版的 full LTO 在連結 vmlinux 時要用到約 28 GB 記憶體，GitHub 免費 runner 只有 16 GB；ThinLTO 峰值約 6 GB，KMI 的 CRC 相同，但 Image 和本機正式版不是同一個二進位檔，只用來檢查，不要拿去刷機。CI 只用公開的 ACK 原始碼、AOSP clang 和打包工具，不需要原廠韌體，所以不做原廠模組的離線驗證。版本字串裡的 commit 編號會和本機建置不同。也可以在 Actions 頁面用 “Run workflow” 手動執行。

## 開機與寫入

先暫啟，確認正常後再寫入。寫入前務必用 root 備份目前的 boot 分區，詳細步驟見指南第 7 節。

```bash
adb reboot bootloader
fastboot boot dist/M21-boot-*.img                 # 只載入 RAM，重開機就回到原本的 kernel
fastboot getvar current-slot                      # 確認後再寫入對應 slot
fastboot flash boot_<slot> dist/M21-boot-*.img
```

## 驗證狀態

- **一般版，搭配原廠模組**：暫啟與寫入後都能正常開機，載入的模組數和原廠相同（310 個）；觸控、按鍵、耳機輸出、音量、USB adb、充電、Wi-Fi、藍牙與 DSD 播放正常。開機時有 6 個 WARNING，都來自原廠模組；換上 `vendor-modules` 分支修正過的重建模組後為 0 個。
- **精簡版（含內建 KernelSU），搭配重建模組**：310 個模組載入，開機 WARNING 0 個，上述功能正常，KernelSU 可以取得 root。
- **FW 1.1.1 原廠模組**：對一般版的離線驗證通過，還沒有實機測試。
- **5.15.227（目前的上游版本）**：四種組合都建置成功並通過 KMI 比對，1.1.0、1.1.1 原廠模組對一般版的離線驗證也通過；`vendor-modules` 的重建模組（一般版與精簡版）也通過封裝時的離線檢查。2026-12-26 用 `fastboot boot` 暫啟精簡版（內建 KernelSU），搭配先前在 5.15.223 上寫入的 FW 1.1.1 重建模組：310 個模組載入，開機 WARNING 0 個，觸控、按鍵、HOLD、耳機輸出（含 DSD）、藍牙、Wi-Fi、充電、關螢幕後喚醒正常。還沒測試：寫入 boot、一般版、用 5.15.227 新編的重建模組、系統深層休眠（測試期間沒有進入）。本節其他實機結果來自 5.15.223 或更早的版本。
- **補丁 0005–0011，精簡版＋內建 KernelSU＋FW 1.1.1 重建模組**：310 個模組載入，開機 WARNING 0 個。USB DAC 模式（搭配 `m21-uac-fix`）接 Windows 能出聲，PCM 44.1k～384k 的取樣率切換正常，DoP 的 DSD64 會切到 DSD 輸出；`/proc/quec_*`、NTFS、microSD（開機約 10 秒時偵測到）正常。
- **USB DAC 的已知限制**：M21 和原廠一樣只向電腦宣告到 384 kHz，並從第一個封包的大小判斷取樣率。電腦端如果把音訊重新取樣（例如 Windows 共用模式固定在 384 kHz），DoP 的 DSD128 會被破壞成雜訊；請用 ASIO 或 WASAPI 獨佔模式播放。補丁 0006 的 705.6/768 kHz 在本機播放時會先降到 192 kHz 再送進 DAC，USB DAC 模式下電腦也不會送這兩種取樣率，所以還沒有實際用上。
- **補丁 0010，FW 1.1.1＋5.15.223 版 kernel**：接 FiiO KA15 測試。FiiO Music 以獨佔模式（usbfs）拿走 DAC 後，音效卡會從系統消失；強制停止 FiiO Music 後，介面立即還給 `snd-usb-audio`，不必重插，其他程式接著能以 44.1k～768k 的音源播放（系統最高送出 384k）。只測過這一台 DAC 和「程式結束」這種釋放方式。
- **還沒驗證**：長時間的休眠喚醒與播放；用 ASIO 播 DSD128；SELinux 為 enforcing 的裝置。

## 跟進上游

上游有兩種分支可以跟，`UPSTREAM_REF` 記錄目前跟的是哪一種：

- **開發分支 `android13-5.15`**（目前使用）：ACK 每天合入的修正都在這裡，最新，但沒有 release 那樣的整批測試。
- **release 分支** `android13-5.15-<年>-<月>`：大約每季從開發分支切出一個（月份為 `03`、`06`、`09`、`12`），都沒有對應的 tag。

`scripts/check-upstream.sh` 會列出 `UPSTREAM_REF` 上的新 commit 和 KernelSU 的新 tag；跟 release 分支時，也會列出更新的 release 分支。有更新時 exit 1；`.github/workflows/upstream-check.yml` 每週一自動執行它，有更新時該次執行失敗，GitHub 會寄信通知 repo 擁有者（排程只在預設分支執行，repo 60 天沒有活動時 GitHub 會暫停排程）。kernel.org 的 5.15 LTS 已經結束（最後一版是 5.15.227）；之後由 ACK 自行合併與維護，不要自己把 LTS 版本合進來，以免改變 KMI。

例如要更新到開發分支的最新 commit（或改跟 release 分支時，把參數換成 `android13-5.15-2027-03` 這類名稱）：

```bash
scripts/update-upstream.sh android13-5.15
#   exit 0：完成；exit 2：config 有變動，請檢查 config/m21.config.new；exit 1：補丁衝突或 KMI generation 改變
#   補丁衝突時：在 ~/kernel-common 解決後執行 git am --continue，再用同一個參數重跑，會從下一個補丁接著套
scripts/build.sh                     # KMI 比對必須通過（crc_diff=0、ns_diff=0、removed=0）
sudo python3 scripts/verify-all-modules.py --kernel-config ~/out-m21/.config ~/out-m21/vmlinux.symvers
scripts/pack.sh && fastboot boot dist/M21-boot-*.img      # 實機確認開機、USB、音訊、Wi-Fi、藍牙
cp ~/out-m21/vmlinux.symvers kmi/vmlinux.symvers          # 只有確認相容時才更新參考檔
git add -A && git commit -m "Rebase onto <branch>"
```

有用精簡版的話，還要：

```bash
VARIANT=slim scripts/build.sh        # 停在 "olddefconfig overrode slim options" 時，檢查並更新 config/m21-slim.fragment
cp ~/out-m21-slim/vmlinux.symvers kmi/vmlinux-slim.symvers   # crc_diff 不為 0 時，所有重建模組都要重編
```

vendor-modules 分支那邊，依 fragment 的變動重新產生 `vendor/bengal-m21-slim.config`（指令在檔頭），用 `SLIM=1` 重建全部模組。gpiolib-quectel 的導出 CRC 若改變，`vendor/symvers/quectel-slim.symvers` 也要更新。

**注意事項**
- **`KMI_GENERATION` 必須維持 8**。原廠模組是針對 android13-5.15 KMI 8 編譯的；如果 generation 變了，`update-upstream.sh` 會直接停止。
- 更新後要確認 `CONFIG_I2C_GPIO=y` 還在，並用 root 確認沒有任何裝置停在 `waiting_for_supplier=1`。少了 i2c-gpio，USB 會失效，開機也會被重設（原因見指南第 8 節）。
- 建置時源碼必須是已 commit 的乾淨狀態，所以版本字串是 `<版本>-m21-android13-8-g<commit>`，不會帶 `-dirty`。

## 精簡版（slim）

`VARIANT=slim scripts/build.sh` 會在 `m21.config` 上再套用 `config/m21-slim.fragment`：

- 關閉 M21 用不到的功能：HiSilicon／Allwinner 平台、KVM 與 virtio／vhost／vsock、TIPC、IEEE 802.15.4／6LoWPAN、CAN、WireGuard、NFC、`IKHEADERS`、`DEBUG_INFO_BTF`。
- 關閉 M21 沒有的硬體：其他 SoC 的 PCIe／UART、ARM 參考平台的 PL011／PL030／PL031／SCPI、PCI 版的 UFS／DWC3／EHCI、PS/2 鍵盤、USB 網卡與攝影機、紅外線接收、特殊 HID 裝置（Nintendo、Steam、Wiimote、Wacom 等）、Broadcom 藍牙。這一組不改變任何 CRC，少掉的導出符號也沒有模組使用。Android 13 FCM（level 7）要求的 `HID_PLAYSTATION`、`HID_SONY`、`INPUT_JOYSTICK`、`JOYSTICK_XPAD` 保留。
- 開機即啟用 Multi-Gen LRU（`CONFIG_LRU_GEN_ENABLED=y`）。
- 刻意保留：KASAN、KPROBES、KFENCE（模組會匯入它們的符號），以及 Android 13 FCM 要求的 L2TP、PPPOL2TP、PPTP。要再關閉選項時，先對照原廠 system 分區 `/system/etc/vintf/compatibility_matrix.7.xml` 裡 5.15 的 kernel 需求，並確認少掉的導出符號沒有模組使用。

`Image` 從 46.4 MB 降到 35.4 MB；只套用第一組設定時，實測 `MemTotal` 已多出約 9.4 MB。

**原廠模組無法載入精簡版。** 關閉 `DEBUG_INFO_BTF` 會改變 `struct module`，約 9,800 個 KMI 符號的 CRC 隨之改變。vendor_boot、vendor_dlkm、system_dlkm 的模組必須用同樣的選項全部重建（`vendor-modules` 分支，`SLIM=1 scripts/build-vendor-modules.sh`），並寫入對應的 vbmeta。只寫入 boot.img 會開不了機。

```bash
VARIANT=slim scripts/build.sh        # 輸出到 ~/out-m21-slim 與 dist-slim/，KMI 和 kmi/vmlinux-slim.symvers 比對
scripts/pack.sh dist-slim/Image      # 產生 dist-slim/M21-boot-<release>.img
```

## 內建 KernelSU

`KSU=1 scripts/build.sh` 會把 [KernelSU](https://kernelsu.org) 編進 kernel，不必再用其他工具修補 boot.img 來取得 root。KernelSU 的版本固定在 `UPSTREAM` 的 `KSU_TAG`／`KSU_COMMIT`。補丁 0004 只在 `drivers/kernelsu` 存在時才讀取 KernelSU 的 Kconfig；`build.sh` 在 `KSU=1` 時建立這個連結，否則移除它，所以不開 KernelSU 的建置不受影響。KernelSU 只用 kprobes，不改動任何導出符號，KMI 比對照樣是 `crc_diff=0`，可以和 `VARIANT=slim` 一起用。

```bash
. ./UPSTREAM
git clone --filter=blob:none "$KSU_URL" ~/KernelSU   # 不能用 --depth：版本號是 commit 數
git -C ~/KernelSU checkout "$KSU_TAG"
KSU=1 scripts/build.sh                     # 輸出到 ~/out-m21-ksu 與 dist-ksu/
VARIANT=slim KSU=1 scripts/build.sh        # 精簡版：~/out-m21-slim-ksu 與 dist-slim-ksu/
scripts/pack.sh dist-ksu/Image
```

寫入 boot 後，從 KernelSU 的 GitHub Release 安裝和 `KSU_TAG` 同版本的 KernelSU Manager，在 App 裡授權需要 root 的程式。kernel 內建了官方 Manager 的簽章雜湊，只認官方簽署的 App。原本用 APatch 修補過 boot 的話，`/data/adb/ap`、`/data/adb/apd` 會留在裝置上，不影響 KernelSU。

## CPU 深度省電（KernelSU 模組）

原廠 vendor 分區的 `/vendor/bin/init.kernel.post_boot-bengal.sh` 在開機最後執行 `configure_performance_parameters`，把 `/sys/devices/system/cpu/qcom_lpm/parameters/sleep_disabled` 設成 `Y`（腳本註解：disable low power mode）。這樣 CPU 閒置時只會進入 WFI，不會進入 C3 和 cluster 的深度省電狀態。同一個目錄給另一款 SoC 用的 `-iot` 版腳本，在同一位置寫的是 `N`。這是 vendor 的設定，與 kernel 無關，所以用 KernelSU 模組處理，不改任何分區。

`ksu-modules/m21-deep-idle/` 的 `service.sh` 會等到 `vendor.post_boot.parsed=1`（開機腳本跑完），再把 `sleep_disabled` 設回 `N`：

```bash
(cd ksu-modules/m21-deep-idle && zip -q /tmp/m21-deep-idle.zip module.prop service.sh)
adb push /tmp/m21-deep-idle.zip /data/local/tmp/
adb shell su -c '/data/adb/ksud module install /data/local/tmp/m21-deep-idle.zip'   # 重開機後生效
```

也可以在 KernelSU Manager 的「模組」頁安裝同一個 zip。要恢復原廠設定，就在 Manager 停用或移除模組，再重開機。

實測（播放 DSD，關螢幕，拔掉 USB，每段 3 分 40 秒，依序為開／關／開）：平均電流 328.7 mA／340.0 mA／325.5 mA，開啟後約少 13 mA（約 4%）；大部分耗電來自 DAC 與耳機放大器，所以省得不多。開啟後試聽 DSD 與高取樣率 PCM，沒有雜音或斷續；重開機後模組自動套用，CPU 正常進入 C3。休眠喚醒、藍牙與 USB DAC 輸出還沒做長時間測試。

## USB DAC 模式（KernelSU 模組）

在 M21 上切到 USB DAC 模式時，原廠的 `/vendor/etc/init/hw/init.fiio.usb.rc` 會停掉 adbd，刪掉 USB gadget 設定裡名為 `f1`～`f9` 的連結，加入 UAC2，再重新啟用 USB。但 Android 的 USB gadget HAL 建立的連結叫 `function0`、`function1`（MTP 和 adb），沒有被刪掉。重新啟用時要連同已經停掉的 adb 一起綁定，所以失敗（dmesg：`failed to start g1: -19`），電腦看不到 M21，畫面停在「等待連接」。

`ksu-modules/m21-uac-fix/` 的 `service.sh` 每 2 秒檢查一次：`sys.usb.config` 變成 `uac2` 而 USB 沒有啟用時，刪掉殘留的 `function*` 連結並重新啟用 USB，每次切換只處理一次，並寫一行系統 log（標籤 `m21_uac_fix`）。安裝方式和「CPU 深度省電」相同：

```bash
(cd ksu-modules/m21-uac-fix && zip -q /tmp/m21-uac-fix.zip module.prop service.sh)
adb push /tmp/m21-uac-fix.zip /data/local/tmp/
adb shell su -c '/data/adb/ksud module install /data/local/tmp/m21-uac-fix.zip'   # 重開機後生效
```

實測：裝了模組後 Windows 能辨識 M21 的 USB 音訊裝置；搭配補丁 0005（FiiO 的 USB 音訊驅動修改，見指南 2.5 節）可以正常出聲。切回一般模式後 adb 不會自己恢復，要在開發人員選項關掉再打開 USB 偵錯。

## 授權

`patches/` 是 Linux kernel 的修改，依 kernel 的授權為 GPL-2.0-only。散佈編好的 `Image` 或 boot.img 時，必須同時提供對應的源碼：上游 commit 加上本專案的補丁和 config。本專案不包含 FiiO 的韌體或模組。
