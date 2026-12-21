# Kiểm chứng kernel và kết quả trên ESP32-S3 N16R8

[Báo cáo đo trên bo](report/main-1-M6.pdf) · [Dữ liệu 70 lượt](results/board-01/measurements.csv) · [Kết quả theo tiêu chí](results/board-01/VERDICT.md)

## Kết quả trên ESP32-S3 N16R8

Nhóm dùng ESP-IDF v6.1, FreeRTOS V10.5.1, hai lõi 240 MHz, tick 1 ms và 8 MiB PSRAM Octal. Mỗi cấu hình chạy 5 lần trên mỗi tải. Ảnh do phần mềm tạo. Tác vụ nhiệt độ đọc cảm biến trong chip mỗi 10 ms. Số ảnh dưới đây giống nhau trong cả 5 lần đo của mỗi tổ hợp.

| Cấu hình | Đợt 96 ảnh | Bên nhận chậm, 144 ảnh | H chờ khi M chiếm CPU 300 ms |
|---|---:|---:|---:|
| M0–M2 | 17/96 | 126/144 | Không áp dụng |
| M3–M4 | 95/96 | 144/144 | 338 ms |
| M5 | 96/96 | 144/144 | 338 ms |
| M6 | 96/96 | 144/144 | 38 ms |

Cả 70 lượt đều có log hợp lệ. **12/13 tiêu chí đạt**. B4 yêu cầu M3–M6 xử lý đủ 96 ảnh ở mọi lượt. M3 và M4 đều ghi nhận một lần chờ quá hạn mỗi lượt. Trong tải có bên nhận chậm, M5 chờ khoảng 12,25 giây so với 9,47 giây ở M4. Hai cấu hình cùng xử lý đủ 144 ảnh.

Trong cả hai tải ảnh, B chuyển đúng hạn 129.129/129.129 mẫu. Phép thử HOARD đánh giá riêng khả năng xin SRAM. Khi SYSTEM chiếm SRAM, B thất bại 150/150 lần ở từng cấu hình M0–M3 và 0/150 lần ở M4–M6.

[Kiểm thử bổ sung](results/board-tests/) ghi nhận cả 16 bản cài lỗi báo thất bại. Hai ca 3 và 14 chỉ báo lỗi ở bước khởi động. T26 không mất lần đánh thức nào trong 100.000 vòng. Điểm giám sát số 1 phát hiện lần ghi vượt vùng dự trữ.

[Thống kê ext](results/board-01/ext-stats.md) · [Thống kê W2](results/board-01/w2-stats.md) · [Cách chạy](docs/07-lenh-chay.md)

## Số liệu lưu trữ của phiên bản trước

> Các bảng dưới đây lưu số liệu của phiên bản trước M6. Kết quả của phiên bản hiện tại nằm ở đầu trang.

## Thiết kế phép đo

Một bo thật, UART COM7 ở 115200 baud, CPU 240 MHz, hai lõi, tick 1 kHz, flash DIO 16 MiB và PSRAM Octal 8 MiB ở 80 MHz. ESP-IDF v6.1 tại commit `fff9895c82d744c7237be8847347bdd1b07c6643`, FreeRTOS V10.5.1. Cùng nguồn ứng dụng, cùng 96 yêu cầu, thay đổi cấu hình lúc biên dịch. Mỗi hàng ghi **một lượt đo**. Các file liên kết là bản trích nguyên dòng dữ liệu thí nghiệm sau khi loại log ROM và log khởi động IDF.

| Log | Đã xử lý / bỏ | Giây | Khung/s | B đúng hạn | Lần A chờ PSRAM | SRAM trống lúc tải queue (byte) |
|---|---:|---:|---:|---:|---:|---:|
| [M0 gốc](results/kernel-M0.txt) | 17 / 79 | 2,160 | 7,87 | 217/217 | 0 | 52.924 |
| [M1 kế toán](results/kernel-M1.txt) | 17 / 79 | 2,206 | 7,71 | 221/221 | 0 | 57.812 |
| [M2 hạn mức](results/kernel-M2.txt) | 17 / 79 | 2,206 | 7,71 | 221/221 | 0 | 66.264 |
| [M3 chờ](results/kernel-M3.txt) | 96 / 0 | 12,366 | 7,76 | 1.237/1.237 | 79 | 66.264 |
| [M4 dự trữ](results/kernel-M4.txt) | 96 / 0 | 12,344 | 7,78 | 1.235/1.235 | 79 | 62.276 |
| [M5 thích nghi](results/kernel-M5.txt) | 96 / 0 | 12,345 | 7,78 | 1.235/1.235 | 81 | 62.276 |

**Kết luận trực tiếp.** M0 bỏ ngay khi thiếu bộ đệm. Vì thế nó hoàn tất sớm và chỉ thực hiện phép Sobel cho 17 khung. M2 vẫn bỏ khung khi chạm trần. Từ M3, producer có thể ngủ và thử lại khi consumer trả một khung. Chuyển từ M2 sang M3 giải thích bước tăng tỷ lệ hoàn thành từ 17,7% lên 100% trong tải này. M3–M5 có cùng checksum `542cb83c`. Tốc độ xử lý mỗi giây tương đương trong các lượt ghi nhận. Chưa có bằng chứng về tăng tốc hay lợi ích deadline của B vì cả sáu bản đều đạt 100%. Số mẫu B khác nhau do thời gian chạy khác nhau.

**Tác dụng riêng của M5.** Ở mốc xử lý khung thứ nhất, A giữ 2 MiB so với 4 MiB ở M4. Đến khung 8, hai con số là 5,5 và 7,5 MiB. Từ khung 16, M5 cũng đạt đỉnh 7,5 MiB. Trần tăng 11 lần và giảm 8 lần, cuối cùng về 2 MiB. Bước cuối có thể về thẳng mức sàn khi không còn khối. Đây là bằng chứng về điều chỉnh ngân sách theo tải. Hiệu quả giảm đỉnh hoặc giảm thời gian xử lý so với M4 chưa được chứng minh.

## Dung lượng và hiệu năng

- M5 giữ tối đa 7.864.320 byte PSRAM trong miền A, bằng 93,75% dung lượng vật lý. Bộ cấp phát báo còn 521.808 byte tại điểm lấy mẫu thấp nhất. A đọc 96 × 512 KiB dữ liệu ảnh và tái sử dụng bộ đệm ba dòng SRAM. Khối ảnh được trả ngay sau khi tính xong.
- SRAM khả dụng trước đợt queue là 369.852 byte. Sau khi giữ 36 queue tải và các bộ đệm liên quan, còn 62.276 byte. Mức giảm quan sát được là 307.576 byte, khoảng 83,2% dung lượng khả dụng ban đầu. `sram_peak=310112` là phí đỉnh của miền A, tính cả chi phí đã có trước đợt queue và làm tròn. Hai cách đếm khác nhau. `sram_low` lấy tại cuối đợt queue. `psram_low` lấy sau các lần cấp phát ảnh. Cả hai đều là số lấy mẫu.
- TCB tăng từ 108 lên 120 byte. M5 báo 2.931 byte cho các biến quản lý được đếm bằng `sizeof` và 4.096 byte pool. Con số này chưa bao gồm căn chỉnh khi liên kết, mã máy và chi phí gián tiếp.
- 81 lần chờ PSRAM có tổng thời gian 8.412 tick, 0 lần hết hạn. Thời gian đó nằm trong thời gian chạy của ứng dụng và chồng lấp với xử lý Sobel. Khi kết thúc, cả A và B đều không còn phí đang giữ chỗ, bộ nhớ đang tính phí hay khối pool chưa trả.

### Chi phí một cặp thao tác, đơn vị chu kỳ CPU

Mỗi phép đo có 10.000 mẫu trên một task ghim lõi 1. Đọc bộ đếm chu kỳ trước và sau cặp thao tác, lưu mẫu ngoài khoảng đo, sắp xếp rồi lấy hạng 5.000 và 9.900. Mục queue đo cả tạo và xóa queue 8 phần tử × 32 byte. Phép đo có thể chứa thời gian ngắt và chuyển tác vụ.

| Phép đo | M0 P50 | M0 P99 | M0 max | M5 P50 | M5 P99 | M5 max |
|---|---:|---:|---:|---:|---:|---:|
| Cấp và trả 32 B | 1426 | 1472 | 2692 | 2607 | 3658 | 7300 |
| 128 B | 1448 | 1496 | 2714 | 2629 | 3748 | 3912 |
| 256 B | 1448 | 1499 | 2714 | 2629 | 3748 | 3920 |
| 512 B | 1448 | 1499 | 2720 | 2629 | 3754 | 3920 |
| 1024 B | 1448 | 1496 | 2720 | 2629 | 3754 | 3920 |
| Tạo và xóa queue | 1820 | 1893 | 3774 | 3036 | 4162 | 6456 |

Với 256 byte, chi phí trung vị tăng 1.181 chu kỳ, xấp xỉ 4,92 µs ở 240 MHz. Tạo và xóa queue tăng 1.216 chu kỳ, xấp xỉ 5,07 µs. Đây là chi phí nhìn thấy được của cơ chế quản lý. Đo thời gian CPU cho một cặp thao tác chưa xác định băng thông SRAM hay PSRAM tối đa.

## Bằng chứng thay đổi bên trong kernel

| Kiểm tra | Quan sát M5 | Ý nghĩa |
|---|---|---|
| `tools/verify_kernel.py` | `pvMemDomainAlloc` tại `0x42006b8c`, `xTaskCreatePinnedToCoreInDomain` tại `0x42011808`, `vMemDomainBlock` tại `0x420118a4`. M0 không liên kết ba hàm này. | Kiểm tra map và đường dẫn trong compile_commands. Địa chỉ có thể thay đổi khi build lại. |
| Đối tượng động | Phí A đi từ 4.224 lên 5.328 rồi về 4.224 byte, task con nhận miền A. | Thử queue, semaphore, event group, stream buffer, timer và vòng đời task. |
| T04 | `xQueueCreate` trả NULL, bộ đếm quota tăng 1 và khối SRAM trống lớn nhất còn 31.744 byte. | Kernel chặn do ngân sách ngay cả khi backend còn khả năng cấp. |
| T24, T27 | Hết hạn sau 20 tick. Xóa tác vụ bị chặn thành công. | Kiểm tra hai đường rời danh sách chờ. |
| MEMTOP | `quota-probe` ở trạng thái `Blocked` với `MEMWAIT_QUOTA`. | Đọc thông tin do kernel xuất từ TCB. |
| Đánh thức chéo lõi | Bản trình diễn chạy 100 vòng. [Bản stress](results/kernel-stress.txt) đạt 100.000 vòng, hoàn phí đúng chủ và hoàn tất tải ảnh. | SYSTEM quan sát tác vụ A đang bị chặn rồi giải phóng hộ. Đây là kiểm thử một waiter. |
| Pool | Ban đầu 1, đỉnh 16, chuyển sang heap thường 1 lần, sau thử còn 1. | Một khối chứa TCB của B. Trong tải ảnh, 1.235 gói B dùng pool và không có lỗi cấp phát. |

`END,PASS` xác nhận bài đo hoàn tất và các kiểm tra toàn vẹn của firmware đạt. Một lượt vẫn có thể bỏ khung. [check_run.py](tools/check_run.py) kiểm tra thêm mã kiểm khi đủ 96 khung và tách tiêu chí đủ khung, đúng hạn bằng `complete_and_on_time`.

### Tái lập thử tải kéo dài

```powershell
idf.py -B build/stress -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/stress.defaults' build
python tools\verify_kernel.py build/stress 5
idf.py -B build/stress -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 240 --out build\stress-01.log
python tools\check_run.py build\stress-01.log
.\tools\build_demo.ps1 -Mode 5 -Port COM7 -Flash
```

### Trình bày với giảng viên

1. Mở log M2 và chỉ ra T04 cùng kết quả 17/96 khung. Đề nghị phân biệt cạn quota với thiếu khối vật lý.
2. Chạy M5 trên bo. Khi giao diện báo A đang chờ bộ nhớ, chú ý số mẫu nhiệt độ B vẫn tăng. Quan sát vạch hạn mức đổi theo tải.
3. Kết thúc, kiểm tra `live=0`, `pending=0`, 96/96, số mẫu đúng hạn và mã kiểm. Mở bảng M3–M5 để tách ba tác dụng của chờ, dự trữ và điều chỉnh.
4. Mở diff kernel, chỉ đường đi `xQueueCreate → pvPortMalloc → pvMemDomainAlloc` và đường chờ `vMemDomainBlock → vTaskPlaceOnEventList`. Kết thúc bằng chi phí CPU và các giới hạn của thí nghiệm.
