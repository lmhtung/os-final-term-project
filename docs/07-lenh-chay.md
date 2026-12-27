# 07 · Chạy demo trên Windows và Ubuntu

Dùng ESP32-S3 N16R8 qua cổng USB–UART. M5 là bản trình diễn chính. Nếu bo đang chứa M5, chỉ cần mở môi trường ở mục 1 rồi chạy web ở mục 2. Chuyển chế độ sẽ ghi firmware mới lên bo. Mỗi thời điểm chỉ mở một trong các công cụ web, IDF Monitor, capture hoặc campaign.

## 1. Mở đúng môi trường

**Windows** · Mở **ESP-IDF v6.1 PowerShell** trong Start, hoặc mở terminal ESP-IDF trong VS Code. Các lệnh dưới đây giả định COM7. Kiểm tra lại khi đổi máy hoặc đổi cổng USB.

```powershell
Set-Location B:\OS\os-btl
$uart = 'COM7'
idf.py --version
git -C $env:IDF_PATH rev-parse HEAD
git -C $env:IDF_PATH status --porcelain -- components/freertos
python -c "import sys,serial; print(sys.executable,serial.__version__)"
python -m serial.tools.list_ports -v
```

**Ubuntu** · Điều chỉnh đường dẫn theo nơi cài SDK và nơi clone dự án. Nếu ESP-IDF đã được kích hoạt thì bỏ qua lệnh `source`.

```bash
source "$HOME/esp/esp-idf/export.sh"
cd "$HOME/os-btl"
uart=/dev/ttyUSB0
idf.py --version
git -C "$IDF_PATH" rev-parse HEAD
git -C "$IDF_PATH" status --porcelain -- components/freertos
python -c "import sys,serial; print(sys.executable,serial.__version__)"
python -m serial.tools.list_ports -v
```

Dùng bản Git ESP-IDF v6.1 `fff9895c82d744c7237be8847347bdd1b07c6643` hoặc v6.1.1 `051e4c4eb20346e043cdd47bc388fde75ff8af63`. Lệnh kiểm tra trạng thái `components/freertos` cần trả về rỗng. Với Ubuntu, nếu thiết bị thuộc nhóm `dialout` và tài khoản chưa có quyền, dùng `sudo usermod -aG dialout "$USER"` rồi đăng xuất và đăng nhập lại. Chỉ chia sẻ mã nguồn giữa hai máy. Mỗi máy tự sinh thư mục `build/` của mình.

## 2. Trình diễn M5

**Windows** · Khi cần nạp lại, chạy một lệnh sau. Script thực hiện build, xác minh kernel rồi flash. Nếu PowerShell chặn script, dùng cách chạy trực tiếp bên dưới.

```powershell
.\tools\build_demo.ps1 -Mode 5 -Port $uart -Flash
```

**Windows và Ubuntu** · Cách chạy trực tiếp tương đương. Từ đây các lệnh chung dùng biến `$uart` đã đặt ở mục 1. Chỉ chạy bước tiếp theo khi bước trước thành công. Dừng nếu thiếu dòng `M5 verified`.

```sh
idf.py -B build/domain -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults" build
python tools/verify_kernel.py build/domain 5
idf.py -B build/domain -p "$uart" flash
```

**Chạy web khi M5 đã ở trên bo**

```sh
python tools/camera_demo.py --com "$uart" --http-port 8765
```

Trên Windows cũng có thể nhấp đúp [Mo-demo.cmd](../Mo-demo.cmd) để mở máy chủ và trình duyệt. Chỉ mở một máy chủ. Tại [bảng theo dõi](http://127.0.0.1:8765/), nhấn **Phát lại** để xem dữ liệu đã lưu hoặc chọn cổng và nhấn **Đo trên bo** để reset và đọc UART. Bo chạy một cấu hình mỗi lượt. Chọn đúng nhật ký rồi nhấn **Lưu log** sau khi web xác minh xong. Dùng `Ctrl+C` trong terminal để tắt máy chủ.

Quan sát `BOOT,mode=M5`, `sensor=chip` và `FRAME`. Tác vụ A tạo ảnh xám, tác vụ Sobel xử lý ảnh trong PSRAM. B đọc cảm biến nhiệt độ trong chip và trao đổi bản tin qua queue cục bộ. `ACCOUNT` cho biết số lần tăng trần, giảm trần và số byte còn giữ. So sánh `IMAGE.processed` với `INVENTORY.frames` và `TEMP.on_time` với `TEMP.samples`. `END,PASS` xác nhận kiểm tra nội bộ của firmware. M0 vẫn có thể PASS dù bỏ khung.

## 3. Đổi chế độ và chạy các bài thử

Trên Windows dùng mẫu sau cho M0 đến M6. Chọn **một** lệnh mỗi lần, sau đó mở lại web. M0 là đối chứng, M5 có trần thích nghi, M6 thêm kế thừa ưu tiên. M1 ghi nhận theo miền, M2 thêm hạn mức, M3 cho phép chờ, M4 dự trữ cho B.

```powershell
.\tools\build_demo.ps1 -Mode 0 -Port $uart -Flash
.\tools\build_demo.ps1 -Mode 6 -Port $uart -Flash
.\tools\build_demo.ps1 -Mode 5 -Port $uart -Flash
```

Trên cả hai hệ điều hành, chọn **một** dòng build phù hợp. Ví dụ mỗi dòng dùng một thư mục riêng để cấu hình đã lưu trong `sdkconfig` không lẫn sang bài khác.

```sh
idf.py -B build/native -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/native.defaults" build
idf.py -B build/m6 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults" build
idf.py -B build/test-m0 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/native.defaults;kernel/extended.defaults" build
idf.py -B build/test-m5 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/extended.defaults" build
idf.py -B build/test-m6 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults" build
idf.py -B build/w2-m5 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/w2.defaults" build
idf.py -B build/w2-m6 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/w2.defaults" build
idf.py -B build/stress-m6 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults;kernel/stress.defaults" build
```

Để build riêng M1–M4 trên Ubuntu, thay `mode=3` bằng số tương ứng.

```bash
mode=3
mkdir -p "build/m$mode"
printf 'CONFIG_FREERTOS_MEMDOM_MODE=%s\n' "$mode" > "build/m$mode/mode.defaults"
idf.py -B "build/m$mode" -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;build/m$mode/mode.defaults" build
python tools/verify_kernel.py "build/m$mode" "$mode"
idf.py -B "build/m$mode" -p "$uart" flash
```

### Xác minh, nạp và lưu một lượt

Ví dụ cho M6 mở rộng. Đổi thư mục, số mode, tên log và `--suite` theo bảng. `capture_serial.py` giữ nguyên log đã có nên mỗi lượt cần một tên mới.

```sh
python tools/verify_kernel.py build/test-m6 6
idf.py -B build/test-m6 -p "$uart" flash
python tools/capture_serial.py --reset --port "$uart" --seconds 240 --out build/ext-m6-01.log
python tools/check_run.py --target board --suite ext build/ext-m6-01.log
```

| Thư mục build | Mode | `--suite` | Dữ liệu cần quan sát |
|---|---|---|---|
| `domain`, `native`, `m1` đến `m4`, `m6` | 5, 0, 1–4, 6 | `demo` | 96 ảnh, số khung bỏ, mẫu đúng hạn |
| `test-m0`, `test-m5`, `test-m6` | 0, 5, 6 | `ext` | HOARD, W1, W3. M5 và M6 có thêm T26 và INVERSION |
| `w2-m5`, `w2-m6` | 5, 6 | `w2` | 144 ảnh, chu kỳ 200 ms, bên nhận chậm thêm 600 ms ở khung 24–35, ngân sách chờ 1.000 ms |
| `stress-m6` | 6 | `stress` | 100.000 vòng ở cả CHECK liên lõi và T26 |

Nếu muốn xem trực tiếp UART của M5 thay cho web, dùng `idf.py -B build/domain -p "$uart" monitor`. Thoát bằng `Ctrl+]`. Muốn dùng `m` để xem bảng tác vụ, gửi khi demo đang chạy. Nếu cổng bận, đóng monitor trong VS Code và các chương trình giữ cổng trước khi thử lại. Khi chạy xong các mode khác, nạp lại M5 theo mục 2.

## 4. Đo tự động

Dùng bản clone Git và giữ nguyên nguồn, SDK, cấu hình trong suốt một loạt. Chọn thư mục kết quả mới cho mỗi kế hoạch. Lệnh đầu ở dưới chạy nhanh hai mode trên một tải. Lệnh thứ hai chạy đầy đủ 14 firmware, 5 lượt mỗi cấu hình, tổng cộng 70 lượt. Cả hai đều nạp lại bo nhiều lần. Đóng web và monitor trước khi chạy.

```sh
python tools/campaign.py results/quick-01 --port "$uart" --modes 0 5 --suites ext --runs 1
python tools/campaign.py results/board-new --port "$uart" --runs 5
```

Nếu bị ngắt, chạy lại đúng lệnh với đúng thư mục. Khi đã có manifest, chương trình tiếp tục kế hoạch cũ. Lượt FAIL được giữ lại. Để đọc lại và tổng hợp kết quả mà không nạp bo, dùng các lệnh sau.

```sh
python tools/campaign.py results/board-01
python tools/stats_runs.py "results/board-01/ext-*.txt"
python tools/stats_runs.py "results/board-01/w2-*.txt"
```

Đọc `manifest.json`, `VERDICT.md` và [ngưỡng đánh giá](06-quy-trinh-do-tren-bo.md). Không gộp QEMU với bo, hay W2 với ext. Dùng [log mẫu trên bo](../BUILD_VERIFICATION.md) để minh họa. Một lượt chưa đủ để tính khoảng tin cậy.

## 5. Kiểm thử và đóng gói

Hai lệnh đầu chạy kiểm thử Python từ repo. Lệnh thứ ba kiểm tra một bản ghi có sẵn trên bo. Hai lệnh cuối kiểm tra dữ liệu QEMU đã có mà không cần cài máy ảo.

```sh
python -m unittest discover -s tools
python -m unittest discover -s regression/arena
python tools/check_run.py --target board --suite stress results/board-tests/stress.txt
python tools/check_run.py --target qemu --suite w2 results/qemu/w2-M6-01.txt
python tools/check_run.py --target qemu --suite stress results/qemu/stress-M6.txt
```

Sau khi build `native`, `domain` và `m6`, kiểm tra kích thước TCB, mã máy M0, các điểm cấp phát và dung lượng firmware.

```powershell
python tools/kernel_evidence.py --native build/native --idf "$env:IDF_PATH" build/domain build/m6
```

```bash
python tools/kernel_evidence.py --native build/native --idf "$IDF_PATH" build/domain build/m6
```

```sh
python tools/audit_allocations.py build/domain
idf.py -B build/domain size
python tools/package_source.py
```

Gói ZIP mặc định được ghi vào `../deliverables/`. Giữ cả bản clone Git để chạy chiến dịch đo và bộ hồi quy arena. SDK, môi trường Python và các thư mục build đều nằm ngoài gói.
