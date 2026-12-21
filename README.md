# Quản lý bộ nhớ theo miền trong nhân FreeRTOS trên ESP32-S3

**[Báo cáo ESP32-S3 · 40 trang](report/main-1-M6.pdf)** · [Mã LaTeX](report/board/) · [70 lượt đo](results/board-01/measurements.csv) · [13 tiêu chí](results/board-01/VERDICT.md) · [Kiểm thử bổ sung](results/board-tests/)

Nhóm đo 7 cấu hình trên ESP32-S3 N16R8 với 2 tải, mỗi tổ hợp chạy 5 lần. Cả 70 lượt đều có nhật ký hợp lệ. Hệ thống đạt **12/13 tiêu chí**. M3 và M4 bỏ một ảnh mỗi lượt dồn dập nên B4 không đạt. Trong phép thử đảo ngược ưu tiên, M6 giảm thời gian chờ của H từ 338 ms xuống 38 ms khi tác vụ trung gian chiếm CPU 300 ms.

**Xem demo trên Windows** · Nhấp đúp [Mo-demo.cmd](Mo-demo.cmd) rồi chọn **Phát lại**. Web đặt hai bản ghi trên bo cạnh nhau. M0 xử lý 17/96 ảnh và M5 xử lý 96/96 ảnh. Cả hai đều chuyển đúng hạn 100% bản tin nhiệt độ trong các lượt này. Xem [cách đọc kết quả](docs/03-demo.md).

ESP32-S3 vừa xử lý ảnh vừa đo nhiệt độ chip mỗi 10 mili giây. Khi ảnh được tạo nhanh hơn tốc độ xử lý, nhóm cho tác vụ tạo ảnh chờ bộ nhớ, điều chỉnh lượng RAM được phép dùng và dành riêng một phần RAM cho tác vụ đo nhiệt độ.

Một ứng dụng chạy trên ESP32-S3 N16R8. Các chế độ M0–M6 biên dịch cùng tải với từng cơ chế được bật lần lượt. M5 là cấu hình trình diễn. M6 thêm kế thừa ưu tiên theo ngân sách. [Kết quả trên bo và giới hạn suy luận](BUILD_VERIFICATION.md) đi kèm log UART trong `results/`.

**[Lệnh chạy trên Windows và Ubuntu](docs/07-lenh-chay.md)** · Build, nạp, mở web, thu log, kiểm tra từng cấu hình và đo tự động.

## Tài liệu hướng dẫn

| Đọc theo thứ tự | Câu hỏi sẽ trả lời |
|---|---|
| **[00 · Đọc trước — Tổng quan đề tài](docs/00-tong-quan.md)** | Kernel làm gì? Nhóm bổ sung gì? Vì sao ảnh thứ năm phải chờ nhưng ảnh thứ sáu có thể được cấp ngay? |
| [01 · Từ phần cứng đến hệ điều hành](docs/01-kernel-va-he-dieu-hanh.md) | Sau reset, ai chạy trước? TCB, ngắt, scheduler và bộ nhớ phối hợp thế nào? Nếu tự viết một nhân tối thiểu thì bắt đầu từ đâu? |
| [02 · Xây dựng và kiểm chứng kernel của dự án](docs/02-trien-khai-kernel.md) | Cần những file nào, nên viết theo thứ tự nào, làm sao build, kiểm tra map, nạp firmware và tái lập thí nghiệm? |
| [03 · Chạy và trình bày demo](docs/03-demo.md) | Cách chạy từ web hoặc UART, đọc kết quả, so sánh M0–M5 và trả lời câu hỏi khi bảo vệ. |
| [04 · Phần mở rộng](docs/04-mo-rong-kernel.md) | Kế thừa ưu tiên khi chờ ngân sách, bảo vệ pool, bộ kiểm thử đầy đủ và cách chạy không cần bo. |
| [05 · Kiểm chứng kernel](docs/05-kiem-chung-kernel.md) | Ca T01–T28 ở đâu? Bộ kiểm thử có bắt được lỗi thật không? Bằng chứng kernel đã đổi, và bộ nhớ nào nằm ngoài tầm kiểm soát? |
| [06 · Quy trình đo trên bo](docs/06-quy-trinh-do-tren-bo.md) | Chạy cả loạt đo bằng một lệnh, với ngưỡng đạt đã chốt trước khi đo. |

Nếu bo đã có M5, có thể đi thẳng tới [hướng dẫn demo](docs/03-demo.md). Dữ liệu dùng để đối chiếu nằm trong [thư mục kết quả](results/).

## Chạy trên Windows

Cắm cáp dữ liệu vào cổng UART của bo. Dùng **ESP-IDF v6.1 PowerShell**, kiểm tra cổng trong Device Manager. Cần Git, Python của IDF có pyserial, CMake, Ninja và toolchain Xtensa.

```powershell
Set-Location B:\OS\os-btl
idf.py --version
git -C $env:IDF_PATH rev-parse HEAD
.\tools\build_demo.ps1 -Mode 5 -Port COM7 -Flash
python tools\camera_demo.py --com COM7 --http-port 8765
```

Mở [bảng theo dõi cục bộ](http://127.0.0.1:8765/), chọn COM7, nhấn **Đo trên bo**. Nút này tạo xung RTS và đọc UART 115200 baud. Dùng **Lưu log** để lưu kết quả của cột đã chọn. Máy chủ chỉ lắng nghe trên loopback. Dừng bằng Ctrl+C. Mỗi lần reset tự chạy một lượt kể cả khi không mở web.

Để xem log thô, đóng kết nối web đang đo trước khi mở `idf.py -B build/domain -p COM7 monitor`. Thoát monitor bằng Ctrl+]. Mỗi thời điểm chỉ một chương trình được giữ COM7. Giao thức bắt đầu bằng `BOOT,mode=M5` và kết thúc bằng `END,PASS` hoặc `END,FAIL`. Nếu không nhận được BOOT, kiểm tra cổng, firmware và xung RTS. Có thể nhấn EN một lần khi phần mềm đang chờ khởi động.

### Từ mã nguồn đến flash

1. Dùng bản Git ESP-IDF v6.1 có đầy đủ submodule tại commit `fff9895c82d744c7237be8847347bdd1b07c6643`, hoặc v6.1.1 tại `051e4c4eb20346e043cdd47bc388fde75ff8af63`. Trên máy mới có thể lấy nguồn bằng `git clone --recursive --branch v6.1 https://github.com/espressif/esp-idf.git esp-idf-v6.1` rồi cài toolchain ESP32-S3 và kích hoạt môi trường của bản đó. IDF này chứa FreeRTOS **V10.5.1** với các thay đổi của Espressif. Bản vá nhắm tới `FreeRTOS-Kernel` hai lõi của IDF. Nhánh `FreeRTOS-Kernel-SMP` có cấu trúc khác.
2. [CMakeLists.txt](CMakeLists.txt) đặt target `esp32s3` và cấu hình riêng cho mỗi thư mục build. [prepare.py](kernel/prepare.py) kiểm tra commit, kiểm tra component FreeRTOS sạch, sao chép vào `build/domain/kernel_src/freertos/` và ghép thay đổi tại các vị trí xác định duy nhất. SDK chung giữ nguyên. Xem diff tại [kernel/freertos.patch](kernel/freertos.patch) hoặc `build/domain/kernel_src/freertos.patch`. Sửa nguồn trong `kernel/` rồi build lại, tránh sửa tệp sinh tự động.
3. CMake chọn component cục bộ. Các tệp `tasks.c`, `heap_idf.c` và `memdom.c` đi vào `esp-idf/freertos/libfreertos.a`. Trình liên kết tạo `os-btl.elf` và `os-btl.map`. IDF tạo `os-btl.bin`. [verify_kernel.py](tools/verify_kernel.py) kiểm tra đường dẫn nguồn, sdkconfig và địa chỉ hàm trong map. M0 loại các symbol mới.
4. Với cấu hình này, `flash` ghi bootloader tại `0x0`, bảng phân vùng tại `0x8000` và ứng dụng tại `0x10000`. Tham khảo `flash_args` khi thay đổi phân vùng. Kernel liên kết tĩnh bên trong firmware. Lệnh flash ghi SPI flash, không cần ghi eFuse hay xóa toàn bộ flash.
5. Sau reset, ROM chọn chế độ boot. Bootloader đọc bảng phân vùng và nạp ứng dụng. Startup của IDF khởi tạo phần cứng và vùng nhớ, tạo main task và khởi động scheduler. Khi [app_main](main/main.c) chạy thì scheduler đã hoạt động. Để truy vết, đọc `components/esp_system/startup.c`, `components/freertos/app_startup.c` của IDF rồi tới `FreeRTOS-Kernel/tasks.c` của component cục bộ.

Lệnh thủ công tương đương cho M5, kèm bước ghi log và kiểm chứng

```powershell
idf.py -B build/domain build
python tools\verify_kernel.py build/domain 5
idf.py -B build/domain size
idf.py -B build/domain -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 45 --out build\run-01.log
python tools\check_run.py build\run-01.log
```

Chọn tên log mới cho từng lượt. Dùng `idf.py -B build/domain menuconfig` nếu cần thay cấu hình. Mỗi thư mục build có `sdkconfig` riêng. IDF giữ giá trị đã chọn khi build lại. Để kiểm tra từ đầu mà vẫn giữ kết quả cũ, dùng thư mục mới, chẳng hạn `idf.py -B build/repro build`. Cấu hình gốc gồm flash 16 MiB DIO, PSRAM Octal 80 MHz, CPU 240 MHz, tick 1 kHz, hai lõi, tối ưu hiệu năng, trace và cấp PSRAM bằng capability.

## Đánh giá hai đề xuất

Bản so sánh xác định đúng giới hạn của arena 8 KiB ở tầng ứng dụng. Một tác vụ có thể gọi `xQueueCreate` trực tiếp và đi vòng qua allocator tự quản trong ứng dụng. Bản đề xuất phát triển kernel có giá trị vì chuyển quyền quyết định vào đường cấp phát đối tượng động của FreeRTOS và đưa trạng thái chờ vào scheduler. T04 và MEMTOP kiểm tra độc lập hai đóng góp đó. Các tham chiếu đến master hoặc v6.1.1 trong tài liệu cần được đối chiếu lại với bản v6.1 đang dùng.

Phạm vi phù hợp là **mở rộng nhân hiện hữu từ mã nguồn**. Nhóm tự viết quy tắc ngân sách, kế toán, danh sách chờ và vùng dự trữ. IDF cung cấp khởi động, chuyển ngữ cảnh, lập lịch ưu tiên, heap vật lý và driver. Viết một kernel từ số 0 còn đòi hỏi mã khởi động, xử lý ngắt, lưu và khôi phục thanh ghi Xtensa, timer tick, đồng bộ đa lõi và driver. Các khâu đó của IDF được giữ nguyên.

| Lớp | Quyết định thiết kế | Mã nguồn cần đọc |
|---|---|---|
| K1. Miền tác vụ | TCB có `uxMemDomain`, `uxChargeTo` và `ucMemWaitReason`. Tác vụ con kế thừa miền trước khi vào Ready. SYSTEM tạo A/B bằng cách tạm tính chi phí tạo task vào miền đích. Kích thước `StaticTask_t` được kiểm tra khi biên dịch. | [prepare.py](kernel/prepare.py), [memdom_tasks.inc](kernel/memdom_tasks.inc) |
| K2. Cổng cấp phát | `pvPortMalloc` và `vPortFree` đi qua kế toán miền. Mỗi yêu cầu làm tròn phí lên bội số 16 byte. Bảng 192 bản ghi lưu địa chỉ, miền, loại RAM và phí, băm vào 64 nhóm. A dùng tối đa 144 bản ghi, B dùng tối đa 48. | [memdom.c](kernel/memdom.c), [memdom.h](kernel/memdom.h) |
| K3. Chờ hạn mức | `pvMemDomainAlloc` nhận thời gian chờ hữu hạn. Mỗi miền có hai danh sách chờ cho SRAM và PSRAM. FreeRTOS quản lý Blocked, hết giờ, xóa task và Ready. | [memdom_tasks.inc](kernel/memdom_tasks.inc), [kiểm thử](main/kernel_domain_tests.c) |
| K4. Dự trữ | 16 khối SRAM tĩnh, mỗi khối 256 byte dành riêng cho B. Khi hết khối, yêu cầu tiếp tục thử ngân sách thông thường. Phần dự trữ được đếm riêng. | `pool_take_locked` và `vMemDomainFree` trong [memdom.c](kernel/memdom.c) |
| K5. Quan sát | `TaskStatus_t` công bố miền và lý do chờ qua `vTaskGetInfo`. Thống kê theo miền cho biết đỉnh, số lần chờ, hết hạn và phí đang giữ chỗ. Gõ phím `m` qua UART trong lúc tải ảnh để in bảng `memtop`. | [memtop.c](main/memtop.c), [camera_demo.c](main/camera_demo.c), [bảng theo dõi](tools/camera_web/app.js) |
| Điều chỉnh PSRAM | M5 đổi trần mềm của A theo tín hiệu chờ và mức sử dụng. Giới hạn cứng vẫn cố định. | `fits_locked` và `vMemDomainFree` trong [memdom.c](kernel/memdom.c) |

### Từ yêu cầu cấp phát đến đánh thức

- Khi `xQueueCreate(8,32)` cần RAM, FreeRTOS cấp phát cấu trúc queue cùng vùng chứa. Phí tính cho miền của tác vụ gọi. API chuẩn trả NULL ngay khi vượt hạn mức.
- Với API chờ, kernel cùng lúc kiểm tra `used + pending + charge` và quyết định đặt task vào danh sách chờ dưới khóa `xKernelLock`. Việc này ngăn một lõi trả bộ nhớ vào khoảng trống giữa kiểm tra và đăng ký chờ. Kernel dùng `vTaskPlaceOnEventList`, danh sách trì hoãn và tick sẵn có.
- Trước khi rời khóa, kernel giữ một bản ghi và cộng `pending`. `heap_caps_malloc` chạy ngoài khóa. Thành công chuyển phí sang `used`, thất bại hoàn tác. Nếu thiếu khối vật lý liên tục hoặc hết bản ghi thì trả lỗi ngay. Chỉ thiếu hạn mức mới dẫn đến chờ.
- Khi giải phóng, kernel gỡ bản ghi, giữ bản sao thông tin chủ sở hữu, trả RAM cho backend rồi hoàn phí đúng miền. Idle hoặc một tác vụ SYSTEM có thể trả hộ. Các tác vụ đang chờ cùng miền và loại RAM được đánh thức để kiểm tra lại ngân sách theo thời gian còn lại. Đánh thức tất cả có chi phí khi nhiều tác vụ cùng chờ và chưa đảm bảo công bằng.
- Giới hạn SRAM thường của A là 304 KiB, B là 24 KiB. Từ M2, trần cứng PSRAM mỗi miền là 7,5 MiB. Hai trần cùng áp dụng lên một vùng vật lý. M5 khởi động A ở 2 MiB, tăng theo bước 512 KiB khi thử lại sau khi chờ. Yêu cầu đơn lớn hơn trần mềm có thể tăng nhiều bước. Khi trả khối và mức dùng còn tối đa một nửa trần, trần giảm một bước. Khi trống, trần về thẳng 2 MiB. Không di chuyển khối đang sống.

## Một demo, bảy cấu hình thực nghiệm

[Ứng dụng](main/camera_demo.c) tạo tải xác định trên bo, không cần module camera. A trên lõi 0 tạo một hàng đợi ảnh và một đợt queue động kích thước 64 × 128 byte để gây áp lực SRAM. Vòng lặp dừng khi chạm quota, đủ 40 queue hoặc gần ngưỡng chừa 48 KiB. Các queue tạo áp lực mô phỏng tồn đọng trong hệ thống, tách biệt với queue truyền khung.

Mỗi khung xám 1024 × 512 byte được tạo trong PSRAM. A trên lõi 1 đọc lần lượt từng dòng, giữ ba dòng trong SRAM, tính Sobel, cộng mã kiểm rồi trả ngay khung cho hệ thống. Queue truyền con trỏ và số thứ tự. Tác vụ tạo ảnh có thể chờ tối đa 200 tick cho yêu cầu bộ nhớ và có thời hạn riêng khi gửi queue. Một lượt 96 khung tương đương 48 MiB ảnh đầu vào nếu xử lý đủ.

B có ưu tiên 6, cao hơn hai task A ưu tiên 4. Mỗi 10 ms, B đọc cảm biến nhiệt độ **bên trong chip**, tạo queue và gói tin, tự gửi và nhận qua queue cục bộ rồi giải phóng. Thời hạn tính từ tick dự kiến đến khi nhận gói, đạt nếu không quá 10 tick. Phép đo chưa bao gồm truyền mạng hoặc phản hồi từ thiết bị bên ngoài.

| Mode | Cơ chế tích lũy | Câu hỏi khi so với hàng trước |
|---|---|---|
| M0 | Đường cấp phát mặc định của IDF, tắt mã mở rộng | Tải làm rơi bao nhiêu khung nếu thất bại là bỏ ngay? |
| M1 | Ghi nhận chủ sở hữu, chưa đặt trần byte | Theo dõi tốn bao nhiêu tài nguyên? |
| M2 | Quota cứng, từ chối ngay | Queue của A có bị chặn dù còn SRAM? |
| M3 | Cho API bộ đệm ảnh chờ ngân sách | Trả một khung có giúp xử lý được khung kế tiếp? |
| M4 | Thêm dự trữ vật lý cho B | Gói nhỏ của B có sử dụng đúng pool? |
| M5 | Điều chỉnh trần PSRAM của A | Khi tải tăng rồi giảm, trần có thay đổi và thu về? |
| M6 | Kế thừa ưu tiên khi chờ ngân sách | Tác vụ giữ ngân sách có thể trả bộ nhớ trước khi tác vụ trung gian kết thúc không? |

Mỗi chế độ là một firmware riêng. Dùng `.\tools\build_demo.ps1 -Mode 0 -Port COM7 -Flash` để đối chứng rồi lặp với mode cần đo. Cuối buổi nạp lại M5. Chạy lần lượt giúp mỗi bản dùng cùng phần cứng và cùng dung lượng RAM. Các tác vụ của tải vẫn chạy đồng thời.

### Giới hạn và việc nên làm tiếp

1. SYSTEM đi thẳng xuống heap mặc định. Các lệnh `malloc`, `heap_caps_malloc` gọi trực tiếp, bộ nhớ tĩnh và driver nằm ngoài cổng kế toán. Chỉ dùng con trỏ hợp lệ với hàm giải phóng tương ứng. Cơ chế này không cung cấp cách ly địa chỉ, chống ghi tràn hay thu hồi tự động mọi khối khi tác vụ bị xóa.
2. Pool B chỉ bảo vệ yêu cầu nhỏ còn khối dự trữ. TCB của chính B đã chiếm một khối. Để chứng minh bảo vệ deadline tốt hơn, cần thiết kế tải có cạnh tranh thật sự với B, giảm có kiểm soát phần SRAM thông thường, đối chiếu M3/M4 và ghi nhận cả lần cấp phát thất bại. Không ép cạn RAM hệ thống đang dùng cho kernel.
3. Để tách hiệu quả của thuật toán thích nghi, so M5 với M4 có nhiều mức trần cố định và một bản M0 có hàng đợi hữu hạn, tái sử dụng khung hoặc chờ ở ứng dụng. Đo diện tích dưới đường bộ nhớ theo thời gian, độ trễ từng khung và mức chiếm dụng CPU. Đỉnh dung lượng chưa đo được băng thông cực đại.
4. [Bộ kiểm thử trên bo](results/board-tests/) bao gồm 16 biến thể M6 cài lỗi, các lượt đối chứng sạch, 100.000 vòng T26 và điểm giám sát phần cứng. [Quy trình đo](docs/06-quy-trinh-do-tren-bo.md) mô tả ngưỡng đánh giá cho loạt chính.
5. Trong repo, bộ kiểm thử arena 8 KiB nằm riêng tại `regression/arena/` để đối chiếu lịch sử và không tham gia build. `DESIGN_ADAPTIVE.md` và `CHANGES_MINH.md` ghi lại giai đoạn allocator ứng dụng. Gói nộp tạo bằng `python tools/package_source.py` chỉ chứa mã đang dùng, cấu hình, tài liệu, log thực nghiệm và manifest.
