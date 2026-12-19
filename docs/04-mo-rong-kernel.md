# 04 · Phần mở rộng: kế thừa ưu tiên, bảo vệ pool và bộ kiểm thử đầy đủ

[Trang chính](../README.md) · [Triển khai kernel](02-trien-khai-kernel.md) · [Chạy demo](03-demo.md) · [Kiểm chứng kernel](05-kiem-chung-kernel.md)

**Trạng thái số liệu.** Mọi kết quả trong trang này lấy từ **máy ảo QEMU của Espressif**, không phải từ bo. Chúng cho biết cơ chế chạy đúng hay sai. Chúng không cho biết tốc độ, số chu kỳ hay độ trễ trên chip. Số đo trên bo trong [BUILD_VERIFICATION](../BUILD_VERIFICATION.md) thuộc phiên bản kernel trước phần mở rộng này và cần đo lại.

## 1. Đã thêm gì

| Phần | Tầng | Nội dung | Mã nguồn |
|---|---|---|---|
| M6, kế thừa ưu tiên theo ngân sách | Kernel | Khi một task phải chờ ngân sách, các task khác cùng miền được chạy ở ưu tiên của task đang chờ cao nhất, cho tới khi nó hết chờ | [memdom_tasks.inc](../kernel/memdom_tasks.inc), [prepare.py](../kernel/prepare.py) |
| Phát hiện bế tắc | Kernel | Đếm số lần **mọi** task của miền cùng chờ ngân sách. Khi đó chỉ timeout hoặc miền khác mới gỡ được | `detect_stall` |
| Phần bản ghi riêng cho từng miền | Kernel | 192 bản ghi chia 144 cho A và 48 cho B | [memdom.c](../kernel/memdom.c) |
| Tính phí cho API `WithCaps` | Kernel | `xTaskCreateWithCaps`, `xQueueCreateWithCaps` và các hàm cùng họ đi qua cổng kế toán | [prepare.py](../kernel/prepare.py) |
| Watchpoint quanh pool của B | Kernel, tùy chọn | Ghi tràn ra ngoài pool làm CPU dừng ngay tại lệnh ghi | `CONFIG_FREERTOS_MEMDOM_GUARD` |
| `memtop` | Ứng dụng | Mỗi task một dòng `TASK,...` gồm miền, trạng thái, ưu tiên và lý do chờ. Mỗi miền một dòng `DOMAIN,...`. Gõ phím `m` để in lại | [memtop.c](../main/memtop.c) |
| Bộ kiểm thử mở rộng | Ứng dụng | T23, T25, T28, W1, W3 và các ca ở mục 4 | [kernel_extended_tests.c](../main/kernel_extended_tests.c) |
| Diff của kernel | Tài liệu | Toàn bộ thay đổi so với FreeRTOS của IDF, đọc được mà không cần build | [freertos.patch](../kernel/freertos.patch) |

Bản vá giống hệt nhau trên ESP-IDF v6.1 và v6.1.1. `prepare.py` chấp nhận cả hai commit và từ chối mọi commit khác.

## 2. Vì sao cần M6

Giả sử miền A có ba task. Task ưu tiên thấp L giữ hết ngân sách. Task ưu tiên cao H xin bộ nhớ và phải chờ L trả. Một task ưu tiên trung bình chiếm CPU nên L không chạy được, và H bị chặn gián tiếp bởi task có ưu tiên thấp hơn nó. Đây là đảo ngược ưu tiên, giống bài toán của mutex.

Mutex có một chủ, nên FreeRTOS chỉ cần nâng một task. Ngân sách có **nhiều chủ**: task nào trong miền cũng có thể là task sắp trả bộ nhớ. Vì vậy M6 nâng mọi task không chờ của miền lên ưu tiên của task đang chờ cao nhất.

- Phần nâng được ghi riêng trong TCB (`ucBudgetPriority`). Trả mutex không làm mất phần nâng do ngân sách, và ngược lại.
- Phần nâng kết thúc khi task chờ được cấp, hết giờ, bị xóa hoặc bị suspend.
- Cái giá: TCB tăng từ 120 lên 128 byte, và task trung bình **cùng miền** cũng được nâng. Cơ chế không có tác dụng với việc chờ khối PSRAM liên tục hay chờ bản ghi, vì các trường hợp đó trả lỗi ngay.

M6 là chế độ riêng. M5 vẫn là cấu hình trình diễn mặc định.

## 3. Lỗi tìm thấy khi mở rộng

| Lỗi | Hậu quả | Xử lý |
|---|---|---|
| Bảng 192 bản ghi dùng chung cho A và B | A tạo nhiều khối nhỏ là hết bản ghi, B bị từ chối dù cả hai còn ngân sách | Chia phần riêng. Ca `RECORDS` kiểm tra |
| Task tạo bằng `WithCaps` tự xóa khi miền đã đầy | IDF cần tạo một task dọn dẹp. Việc đó thất bại với mã −1, còn IDF lại so với 0, nên task tự treo và TCB cùng stack không bao giờ được trả | SYSTEM trả phí cho task dọn dẹp. Ca `CAPS,self_delete_at_quota` kiểm tra. Bỏ phần sửa thì ca này hỏng |
| Xóa một task từ lõi khác đúng lúc nó vào `vTaskSuspend` | Task chuyển từ danh sách chờ dọn sang danh sách suspend, Idle không dọn nữa | **Có sẵn trong FreeRTOS của IDF**: xảy ra cả ở M0, trong 5 trên 6 lượt W1. Đường chờ ngân sách của dự án đã tự kiểm tra. `vTaskSuspend` của IDF giữ nguyên, ứng dụng nên chờ task tự suspend rồi mới xóa |

## 4. Bộ kiểm thử

| Bản ghi UART | Từ mode | Kiểm tra |
|---|---|---|
| `KBENCH` | M0 | Tạo và xóa task, chuyển ngữ cảnh, từ lúc trả bộ nhớ tới lúc task chờ chạy lại. Mỗi phép 10.000 mẫu |
| `RECORDS` | M1 | A dùng hết phần bản ghi, B vẫn cấp phát được |
| `CAPS` | M1 | Phí của API `WithCaps`, và task tự xóa khi miền đầy từ M2 |
| `NOBLOCK` | M2 | Còn ngân sách nhưng không có khối liên tục: trả lỗi ngay, không chờ, hoàn phí |
| `T23` | M3 | Task chờ ở trạng thái Blocked với lý do QUOTA, rồi được đánh thức |
| `T25` | M3 | Ba task chờ được phục vụ theo ưu tiên 5, 4, 3 |
| `T28` | M3 | Gọi API chờ từ ISR, Idle, timer hoặc khi scheduler bị suspend đều bị từ chối |
| `STALL` | M3 | Mọi task của miền cùng chờ: được đếm, và timeout gỡ được |
| `INVERSION` | M3 | Kịch bản ở mục 2. M3–M5 phải chờ hết task trung bình, M6 thì không |
| `MIX` | M3 | Sáu task, năm mức ưu tiên, hai lõi, 24.000 vòng ngẫu nhiên. Không còn phí hay ưu tiên sai |
| `LOAN` | M6 | Ưu tiên được trả lại sau timeout, xóa, suspend, cấp được, và khi đang giữ mutex |
| `W1` | M0 | A tạo task, queue, semaphore và timer liên tục bằng API chuẩn trong 2 giây |
| `HOARD` | M0 | Một task lấy hết SRAM lấy được rồi giữ 300 ms, trong khi B chạy chu kỳ 10 ms. Lượt `b=static` là đối chứng: B có sẵn toàn bộ bộ nhớ từ đầu |
| `W3` | M0 | Phân mảnh: khối và vòng đời đan xen, tách lỗi do hạn mức với lỗi do không còn khối liên tục |

Các ca T01–T19 và T26 nằm trong [kernel_contract_tests.c](../main/kernel_contract_tests.c), xem [bản đồ đầy đủ](05-kiem-chung-kernel.md).

Sau mỗi bước, firmware kiểm tra heap, số task còn lại và phí của từng miền. Còn sót thì in `LEAK` hoặc `ZOMBIE` và dừng với `END,FAIL`.

### Chạy trên bo

```powershell
idf.py -B build/ext -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults' build
python tools\verify_kernel.py build/ext 6
idf.py -B build/ext -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 120 --out build\ext-M6-01.log
python tools\check_run.py build\ext-M6-01.log
```

Bỏ `kernel/m6.defaults` để chạy với M5. Thay bằng `kernel/native.defaults` để chạy với M0.

### Chạy không cần bo

```powershell
python $env:IDF_PATH\tools\idf_tools.py install qemu-xtensa
idf.py -B build/qemu -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults;kernel/qemu.defaults' build
python tools\run_qemu.py build/qemu --out build\qemu-M6-01.log
```

Kích hoạt lại môi trường IDF sau khi cài để có `qemu-system-xtensa` trong PATH. QEMU không có cảm biến nhiệt độ của chip, nên bản này dùng một hằng số và tự ghi `sensor=emulated` trong `BOOT`. Nhịp tick của QEMU không đều, nên T24 cho phép về trễ tới 10 tick khi chạy giả lập. Trên chip giới hạn vẫn là 1 tick.

### Nhiều lượt và khoảng tin cậy

```powershell
python tools\stats_runs.py build\ext-*.log
```

Để build, nạp, đo và đối chiếu ngưỡng cho mọi mode bằng một lệnh, dùng [campaign.py](../tools/campaign.py) theo [quy trình đo](06-quy-trinh-do-tren-bo.md).

Công cụ tính trung bình, khoảng tin cậy 95% bằng bootstrap 10.000 lần lấy mẫu lại và hiệu giữa hai mode liền nhau. Mỗi mode cần ít nhất 5 lượt. Log của bo và của QEMU không được trộn.

## 5. Kết quả trên QEMU

Ngày 2026-12-19, ESP-IDF v6.1.1, hai lõi, PSRAM 8 MiB, 10 lượt mỗi mode, tất cả đều đạt. Mọi bản build không có warning. Mỗi ô "a/b" là số mẫu lỗi trên tổng số mẫu, cộng qua các lượt. Trang [05](05-kiem-chung-kernel.md) có thêm tải W2 và cách đọc cột đối chứng.

| Mode | Lượt đạt | Khung ảnh xử lý | B thất bại, A giữ SRAM | B thất bại, SYSTEM giữ SRAM | Đối chứng: B không cấp phát | Task ưu tiên cao phải chờ (tick) |
|---|---:|---:|---:|---:|---:|---:|
| M0 | 10 | 15–18/96 | 300/300 | 300/300 | 0/300 | — |
| M1 | 10 | 15–17/96 | 300/300 | 300/300 | 0/300 | — |
| M2 | 10 | 15–17/96 | 0/300 | 300/300 | 0/300 | — |
| M3 | 10 | 96/96 | 0/300 | 300/300 | 0/300 | 312 |
| M4 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 312–313 |
| M5 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 312 |
| M6 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 12–13 |

Log đầy đủ nằm trong [results/qemu](../results/qemu/).

- **Hạn mức (M2)** giữ được B khi một task của A chiếm hết SRAM nó lấy được. Không có hạn mức, mọi lần cấp phát của B đều hỏng.
- **Pool dự trữ (M4)** giữ được B cả khi SYSTEM, vốn không có hạn mức, dùng hết SRAM. Đây là bằng chứng mà tải ảnh không cho thấy, vì ở tải ảnh B đúng hạn 100% ngay cả với M0.
- **Kế thừa ưu tiên (M6)** cắt thời gian chờ của task ưu tiên cao. Ở M3–M5 nó phải đợi hết 300 ms của task trung bình.
- **W1 không phân biệt được các mode.** B không lỗi và không trễ ở mọi mode, kể cả M0. Tải này chỉ chứng minh kernel chịu được việc tạo và xóa đối tượng liên tục mà không sót phí.
- **Phân mảnh W3**: yêu cầu thất bại vì không còn khối liên tục trả lỗi ngay ở mọi mode. Hạn mức không chống phân mảnh. Ở M5 và M6, trần mềm từ chối yêu cầu PSRAM lớn của A trước khi heap kịp phân mảnh.
- **MIX**: 960.000 vòng ngẫu nhiên trong 40 lượt, không task nào giữ sai ưu tiên và không còn phí sót.
- **Stress 100.000 vòng** ở M6 đạt cho cả bài đánh thức chéo lõi lúc khởi động và ca `T26`, xem [log](../results/qemu/stress-M6.txt).
- **Watchpoint**: ghi một byte ngay sau khối cuối của pool làm CPU báo `Watchpoint 1 triggered`.

Trong lúc chạy thử, hai ca của bộ kiểm thử từng báo hỏng vì ngưỡng thời gian quá chặt so với nhịp tick của QEMU: T24 về trễ 2 tick và `NOBLOCK` mất 2 tick. Đối chứng cho thấy `vTaskDelay(20)` thuần cũng trễ từ 2 tick trở lên trong 136 trên 3.000 lần, và không lần nào về sớm. T24 được nới cận trên khi giả lập. `NOBLOCK` giờ kiểm tra bộ đếm lần chờ của kernel thay cho đồng hồ. Bảng trên là loạt chạy sau khi sửa.

## 6. Còn thiếu

1. **Đo trên bo.** Chưa có lượt nào của phiên bản này chạy trên ESP32-S3 thật. Cần ít nhất 5 lượt mỗi mode rồi thay các bảng trong `BUILD_VERIFICATION.md`.
2. **Watchpoint trên chip.** Đã thử trên QEMU. Trình gỡ lỗi và tùy chọn kiểm tra cuối stack của IDF dùng chung hai watchpoint này, nên không bật cùng lúc.
3. **Đánh thức.** Trả bộ nhớ vẫn đánh thức mọi task chờ cùng miền và loại RAM. Thứ tự theo ưu tiên, không có cam kết công bằng giữa các task cùng ưu tiên.
4. **Không cách ly địa chỉ.** Miền giới hạn *lượng* bộ nhớ, không ngăn task của A ghi vào vùng của B. Watchpoint chỉ canh hai mép pool.
5. **SYSTEM không có hạn mức.** Ca `HOARD,by=SYSTEM` cho thấy chỉ pool dự trữ của M4 giúp được B khi SYSTEM dùng hết SRAM, và chỉ với khối không quá 256 byte.
