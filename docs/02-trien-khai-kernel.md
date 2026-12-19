# 02 · Xây dựng và kiểm chứng kernel quản lý bộ nhớ theo miền

[Trang chính](../README.md) · [Nền tảng hệ điều hành](01-kernel-va-he-dieu-hanh.md) · [Chạy demo](03-demo.md)

**Đầu ra cần đạt.** Từ một bản clone sạch, tạo được firmware M5, chứng minh nó biên dịch đúng mã FreeRTOS đã mở rộng, nạp lên ESP32-S3 và thu được một lượt UART kiểm tra được. Nếu chỉ muốn trình diễn với bo đã nạp sẵn M5, xem [tài liệu thứ ba](03-demo.md).

## 1. Đặt bài toán trước khi viết code

Ở thử nghiệm 8 KiB trong `regression/arena/`, cơ chế quản lý chỉ áp dụng khi chương trình gọi allocator của nhóm. Một lệnh `xQueueCreate` của FreeRTOS có đường cấp phát riêng. Để kiểm soát cả lệnh này, ta gắn danh tính cho task ngay trong kernel, rồi kiểm tra ngân sách ở cổng cấp phát của FreeRTOS. Để tránh bỏ ảnh khi đã chạm hạn mức, ta cho **API bộ đệm có timeout** chờ trong scheduler. Hai giao diện có hợp đồng khác nhau.

| Yêu cầu | Cách hiện thực | Cách phát hiện sai |
|---|---|---|
| Biết miền của task trước lần chạy đầu | Điền TCB trong lúc khởi tạo | Task con báo sai miền hoặc TCB không còn khớp `StaticTask_t` |
| Hạn chế đối tượng động chuẩn | Đặt cổng tại `pvPortMalloc` và `vPortFree` | T04 tạo được queue dù không còn đủ ngân sách |
| Không trừ vào miền của người trả hộ | Ghi miền trong bản ghi của từng con trỏ | Khi Idle hoặc SYSTEM trả hộ, phí vẫn còn ở A |
| Chờ có hạn trên hai lõi | Kiểm tra và đăng ký chờ dưới cùng khóa kernel | Hết giờ bất thường, task kẹt hoặc không quan sát được lý do chờ |
| Có SRAM cho gói nhỏ của B | Pool tĩnh 16 × 256 byte | Không đạt đỉnh 16, không chuyển sang heap thường hoặc không trả đủ |
| Điều chỉnh theo nhu cầu A | Thay đổi trần mềm PSRAM theo chờ và giải phóng | Trần giữ nguyên khi tải thay đổi hoặc không về sàn khi hết tải |

Giải pháp bổ sung **chính sách** lên bộ cấp phát vật lý của IDF. Kế toán do dự án viết không thay thế thuật toán tìm và gộp các khối vật lý của IDF. Các lệnh `malloc` và `heap_caps_malloc` gọi trực tiếp đi ngoài cổng kiểm soát. API `WithCaps` của FreeRTOS thì có đi qua cổng. Đây là giới hạn quan trọng khi áp dụng sang ứng dụng khác.

## 2. Chuẩn bị môi trường Windows

| Thành phần | Cấu hình đã dùng |
|---|---|
| Bo | ESP32-S3 N16R8, flash 16 MiB, PSRAM Octal 8 MiB, cáp USB truyền dữ liệu cắm cổng UART |
| SDK | ESP-IDF v6.1 ở commit `fff9895c82d744c7237be8847347bdd1b07c6643`, kernel IDF FreeRTOS V10.5.1 |
| Công cụ | Git, ESP-IDF PowerShell, CMake, Ninja, Xtensa GCC, esptool, Python trong môi trường IDF và pyserial |
| Quyền truy cập | Được ghi trong thư mục dự án, được mở cổng COM, component FreeRTOS gốc sạch |

**Trên máy mới**, dùng trình cài ESP-IDF trên Windows, chọn bản phát hành v6.1 và target ESP32-S3. Cài toolchain Xtensa và môi trường Python đi cùng. Nếu đã có SDK đúng phiên bản thì dùng ngay môi trường đó. Python hệ thống có thể cùng tồn tại với Python trong môi trường IDF. Dùng SDK có thông tin Git đầy đủ vì mã chuẩn bị gọi `git rev-parse` và `git status`.

Mở **ESP-IDF v6.1 PowerShell**. Khi có sẵn repo, chuyển thẳng vào thư mục repo. Trên máy chưa có repo, có thể dùng các lệnh sau từ một thư mục làm việc có quyền ghi.

```powershell
git clone https://github.com/lmhtung/os-final-term-project.git os-btl
Set-Location .\os-btl
```

Kiểm tra môi trường trong cùng cửa sổ.

```powershell
$env:IDF_PATH
$env:IDF_PYTHON_ENV_PATH
idf.py --version
git -C $env:IDF_PATH rev-parse HEAD
git -C $env:IDF_PATH status --porcelain -- components/freertos
python -c "import sys, serial; print(sys.executable); print(serial.__version__)"
python -m serial.tools.list_ports -v
```

Đường dẫn Git của IDF phải trả đúng commit trên. Lệnh kiểm tra trạng thái component cần trả về rỗng. Nếu có thay đổi của thành viên khác, hãy dùng một bản SDK sạch riêng để giữ nguyên công việc của họ. COM7 là cổng của bo khi đo, mỗi máy có thể cấp số khác. Có thể build mà chưa cắm bo.

## 3. Các file cần chuẩn bị

| File | Vai trò | Quan hệ phụ thuộc |
|---|---|---|
| [CMakeLists.txt gốc](../CMakeLists.txt) | Chọn chip, cấu hình riêng từng bản build, tạo và ưu tiên component cục bộ | Chạy trước `project(os-btl)` và xác nhận đường dẫn component sau khi chọn |
| [sdkconfig.defaults](../sdkconfig.defaults) | Flash, PSRAM, 240 MHz, 1.000 tick/s, trace, M5 mặc định | Là giá trị khởi tạo, cấu hình đã lưu có thể ưu tiên hơn |
| [kernel/Kconfig](../kernel/Kconfig) | Công tắc mở rộng và mức 1–5 | Yêu cầu đúng target, hai lõi và đường IDF FreeRTOS được hỗ trợ |
| [kernel/prepare.py](../kernel/prepare.py) | Kiểm tra phiên bản, sao chép, ghép thay đổi, tạo diff | Dùng nguồn FreeRTOS từ `IDF_PATH` và file trong `kernel/` |
| [kernel/memdom.h](../kernel/memdom.h) | Khai báo miền, loại RAM, thống kê và các hàm | Header được chép thành `freertos/memdom.h` trong component sinh ra |
| [kernel/memdom_tasks.inc](../kernel/memdom_tasks.inc) | Tạo task theo miền, truy cập TCB, khóa, chờ và đánh thức | Được include ở cuối `tasks.c` để truy cập dữ liệu nội bộ của kernel |
| [kernel/memdom.c](../kernel/memdom.c) | Kế toán, bảng con trỏ, quyết định cấp phát, pool, thu hồi và điều chỉnh | Biên dịch vào `libfreertos.a` khi bật tính năng |
| [native.defaults](../kernel/native.defaults) và [stress.defaults](../kernel/stress.defaults) | Tắt cơ chế cho M0 hoặc tăng số vòng thử lên 100.000 | Chọn một tệp bổ sung phù hợp khi cấu hình |
| [main/CMakeLists.txt](../main/CMakeLists.txt) và [Kconfig.projbuild](../main/Kconfig.projbuild) | Đăng ký source, dependency, số khung và số vòng thử | Mặc định 96 khung và 100 vòng chéo lõi |
| [main/demo.h](../main/demo.h) | Cùng giao diện tạo task, cấp và trả bộ đệm cho các mode | M0 gọi đường IDF, M1–M5 gọi đường miền |
| [main/main.c](../main/main.c) | Kiểm tra phần cứng, chạy preflight, khởi chạy một workload | Điểm vào `app_main` |
| [kernel_domain_tests.c](../main/kernel_domain_tests.c) | Benchmark, đối tượng động, quota, timeout, xóa tác vụ đang chờ, trả hộ, pool | Chạy trước bài tải, sau đó đặt lại số liệu miền |
| [camera_demo.c](../main/camera_demo.c) | Producer, consumer Sobel, cảm biến, trình tự khởi động và kết thúc | Chỉ sử dụng các API đã chọn qua `demo.h` và API chuẩn |
| [tools/](../tools/) | Build, đọc map, ghi UART, kiểm tra log, phục vụ giao diện và đóng gói | Chạy trên PC, không phải một phần firmware |

Các tệp dưới `build/` là sản phẩm tạo lại được. Tránh chỉnh trực tiếp `build/domain/kernel_src/freertos/FreeRTOS-Kernel/tasks.c` vì lần configure tiếp theo sẽ sinh lại nó. Chỉnh mã ghép tại `kernel/prepare.py` hoặc mã chức năng trong `kernel/` và build lại.

## 4. Trình tự viết và kiểm tra từng lớp

### Bước 1. Cố định phiên bản và dựng bản đối chứng

Bắt đầu từ M0 để có mốc kích thước TCB, thời gian cấp phát và tỷ lệ hoàn thành. Cả M0 và M5 dùng cùng quy trình sinh component. Ở M0, các phần mở rộng đặt trong điều kiện biên dịch bị tắt. Không cần cài hai SDK. Cấu hình chọn đường `FreeRTOS-Kernel` của IDF trên hai lõi. Tên tùy chọn `FREERTOS_SMP` trong Kconfig phân biệt triển khai kernel khác, không thể chỉ nhìn tên đó để kết luận hệ thống này chạy một lõi.

### Bước 2. Đưa thay đổi vào đúng component

Hàm `prepare` tạo cây cục bộ trước khi IDF giải quyết dependency. Với mỗi chỗ cần ghép, `replace_once` yêu cầu đúng một vị trí khớp. Nếu SDK đổi cấu trúc, build dừng để người phát triển kiểm tra thay vì âm thầm sửa sai hàm.

| Tệp trong component FreeRTOS sinh ra | Thay đổi cần tìm |
|---|---|
| `FreeRTOS-Kernel/tasks.c` | Mở rộng `tskTCB`, gán miền trong lúc tạo task, xóa lý do chờ khi Ready, xuất trạng thái, include `memdom_tasks.inc` |
| `FreeRTOS-Kernel/include/freertos/FreeRTOS.h` | Tăng kích thước kiểu bộ đệm tĩnh `StaticTask_t` tương ứng |
| `FreeRTOS-Kernel/include/freertos/task.h` | Thêm miền và lý do chờ vào `TaskStatus_t` |
| `heap_idf.c` | Rẽ nhánh ở `pvPortMalloc` và `vPortFree`. M0 duy trì đường gốc |
| `CMakeLists.txt` và `Kconfig` | Đăng ký source mới và các tùy chọn cấu hình |

`_Static_assert` đối chiếu kích thước TCB thật và `StaticTask_t`. Đây là điều kiện cần vì ứng dụng có thể cấp sẵn vùng lưu TCB tĩnh. Thay đổi cấu trúc công khai cũng đòi hỏi biên dịch lại các phần dùng header. Tránh ghép thư viện cũ với header mới.

### Bước 3. Gán miền trước khi task mới được chạy

1. SYSTEM gọi `xTaskCreatePinnedToCoreInDomain`. Hàm lưu `uxChargeTo` hiện tại và tạm chuyển việc tính phí sang miền đích.
2. Khi FreeRTOS cấp bộ nhớ để tạo task qua cổng có kiểm soát, chi phí được ghi vào miền đích. Khi khởi tạo TCB, task nhận `uxMemDomain` và `uxChargeTo` tương ứng.
3. Sau lời gọi tạo task, người tạo khôi phục `uxChargeTo` kể cả khi tạo thất bại. Task bình thường chỉ được tạo qua API này trong chính miền của nó.
4. Kiểm tra bằng task con gọi `xTaskGetMemoryDomain(NULL)`. Trong log M5, `child_domain=1` ứng với A. Tạo xong mới gán miền có thể gây sai vì lõi kia đã có cơ hội chạy task mới.

### Bước 4. Tính phí mà không giữ khóa trong khi cấp phát vật lý

Ví dụ yêu cầu 257 byte được tính 272 byte theo quy tắc làm tròn bội số 16. Phí là đơn vị quản lý ngân sách. Nó không biểu thị kích thước chính xác mà heap vật lý tiêu tốn.

```text
Task A
  xQueueCreate                allocate_buffer(..., EXTERNAL_CAPS, 200)
       |                                     |
  pvPortMalloc                               |
       +----------> pvMemDomainAlloc <-------+
                           |
              xác định miền và loại RAM
                           |
           kiểm tra ngân sách dưới xKernelLock
                           |
            giữ slot và tăng pending, mở khóa
                           |
                     heap_caps_malloc
                         /     \
              thành công       thất bại
                used tăng       trả lại slot
                lưu owner       tăng no_block
                         \     /
                    giảm pending
```

Trong mã thật, các thay đổi `pending`, `used` và bản ghi sau khi backend trả kết quả diễn ra trong cùng vùng khóa. Nếu hai lõi cùng thấy còn 512 KiB và cùng xin 512 KiB, lõi đầu tiên giữ trước `pending`. Lõi sau phải tính cả khoản đang giữ. Quy tắc của từng ngân sách thường là `used + pending ≤ limit ≤ hard_limit`. Pool tĩnh được đếm riêng.

Khi trả, `vMemDomainFree` tra cứu bằng địa chỉ. Với khối được theo dõi, hàm gỡ bản ghi, lưu thông tin cũ, mở khóa để trả heap rồi hoàn phí cho chủ sở hữu đã lưu. Nếu lõi khác vừa nhận lại đúng địa chỉ đó, bản ghi mới không bị gỡ nhầm. Chỉ truyền con trỏ hợp lệ, đúng đầu khối và đúng họ API. Đường dành cho khối SYSTEM không tra thấy trong bảng sẽ chuyển sang `heap_caps_free`.

### Bước 5. Chỉ cho chờ khi có cơ hội thỏa yêu cầu

| Tình huống | Hành vi |
|---|---|
| API chuẩn `pvPortMalloc` do `xQueueCreate` gọi | Không chờ, trả lỗi khi không thể cấp |
| Yêu cầu lớn hơn trần cứng | Từ chối ngay cả khi có timeout |
| Chạm quota, M3 trở lên, API có thời gian chờ dương hữu hạn | Gắn `MEMWAIT_QUOTA`, đặt vào danh sách chờ theo miền và loại RAM |
| Hết slot hoặc backend không tìm được khối | Trả lỗi ngay. Có thể phân biệt bằng `no_record` hoặc `no_block` trong thống kê |
| SYSTEM, ISR hoặc scheduler chưa chạy bình thường yêu cầu chờ | Từ chối đường chờ. API không hỗ trợ chờ vô hạn bằng `portMAX_DELAY` |

`vMemDomainBlock` dùng `vTaskPlaceOnEventList`. Khi có trả phí, `vMemDomainWake` gọi `xTaskRemoveFromEventList` cho các tác vụ đang chờ cùng miền và loại RAM. Mỗi tác vụ được chạy lại phải kiểm tra điều kiện. `TimeOut_t` và `xTaskCheckForTimeOut` giữ ngân sách thời gian còn lại qua các lần thử. Thời gian thực tế tới lúc trả kết quả vẫn phụ thuộc lịch CPU. Xem [tài liệu kernel](01-kernel-va-he-dieu-hanh.md) để hiểu tình huống mất đánh thức.

### Bước 6. Dành RAM cho B và điều chỉnh A

- M4 thêm 16 khối × 256 byte SRAM, chọn khối bằng bitmap. B được xét pool trước với yêu cầu SRAM tối đa 256 byte. Khi hết pool, đường cấp phát thông thường vẫn có thể từ chối. Chỉ khối đang thuộc pool mới được trả về bitmap.
- M5 đặt trần mềm PSRAM của A ở 2 MiB. Khi thử lại sau khi chờ, có thể tăng 512 KiB tới tối đa 7,5 MiB. Yêu cầu đơn lớn hơn trần mềm có thể đưa trần lên bội số phù hợp ngay. Khi giải phóng và tổng phí còn tối đa nửa trần, giảm một bước. Khi hết phí, đặt về 2 MiB.
- Chính sách tác động lên quyết định cấp khối tiếp theo. Nó không di chuyển ảnh đã cấp, thu hồi cưỡng bức con trỏ hay chuyển SRAM thành PSRAM. Cả hai miền vẫn cùng chịu giới hạn dung lượng vật lý.

### Bước 7. Viết ứng dụng sử dụng API

Đoạn rút gọn từ vòng lặp `for` trong hàm `produce` của [camera_demo.c](../main/camera_demo.c) minh họa quyền sở hữu bộ đệm. Biến `i` là số thứ tự khung. Hàng đợi `frames` đã được tạo trước khi vào vòng lặp.

```c
Frame frame = {
    .sequence = i,
    .pixels = allocate_buffer(FRAME_BYTES, EXTERNAL_CAPS, FRAME_WAIT_MS)
};
if (frame.pixels == NULL) {
    ++dropped;
    continue;
}
generate_frame(frame);
if (xQueueSend(frames, &frame, pdMS_TO_TICKS(FRAME_WAIT_MS)) == pdPASS) {
    ++submitted;
} else {
    release_buffer(frame.pixels);
    ++dropped;
}
```

Khi gửi thành công, consumer chịu trách nhiệm gọi `release_buffer` sau khi xử lý. FreeRTOS chép cấu trúc có con trỏ vào queue. Nó không sao chép toàn bộ ảnh. Khi gửi thất bại, producer vẫn sở hữu khung và phải trả. Ở tick 1 kHz, 200 tick tương ứng 200 ms danh nghĩa. Thời hạn cấp bộ đệm và thời hạn gửi queue là hai khoảng độc lập.

## 5. Quy trình build, liên kết và nạp firmware

```mermaid
flowchart TD
    A["SDK đúng commit và mã nguồn repo"] --> B["CMake gọi kernel/prepare.py"]
    B --> C["Component FreeRTOS trong thư mục build"]
    C --> D["Kconfig và sdkconfig của từng mode"]
    D --> E["Ninja và Xtensa GCC biên dịch"]
    E --> F["libfreertos.a và thư viện ứng dụng"]
    F --> G["Liên kết ELF và map"]
    G --> H["Tạo ảnh BIN và kiểm tra kernel"]
    H --> I["Flash qua USB-UART"]
    I --> J["Reset, kiểm thử và chạy demo"]
    J --> K["UART, web hoặc tệp log"]
    K --> L["check_run.py và phân tích kết quả"]
```

### Build trước, nạp sau

Tại thư mục gốc, chạy đoạn sau để biên dịch hai cấu hình độc lập. Chưa cần cắm bo.

```powershell
.\tools\build_demo.ps1 -Mode 0
.\tools\build_demo.ps1 -Mode 5
```

[Script build](../tools/build_demo.ps1) tự chạy [verify_kernel.py](../tools/verify_kernel.py) sau khi biên dịch. Script chỉ nạp khi có `-Flash`. Chọn `-Monitor` nếu cần mở IDF Monitor. Khi chỉ dùng `-Monitor`, hãy đảm bảo bo đã được nạp đúng mode.

| Mode | Thư mục | Cấu hình thêm | Kỳ vọng |
|---|---|---|---|
| M0 | `build/native` | `kernel/native.defaults` | Tắt mở rộng |
| M1 | `build/m1` | `mode.defaults` do script tạo | Ghi nhận chủ sở hữu |
| M2 | `build/m2` | Tương tự với mode 2 | Từ chối khi hết ngân sách |
| M3 | `build/m3` | Tương tự với mode 3 | Cho chờ hạn mức |
| M4 | `build/m4` | Tương tự với mode 4 | Thêm pool B |
| M5 | `build/domain` | Dùng mặc định của dự án | Trần mềm PSRAM của A |

Có thể chạy thủ công để hiểu rõ các bước. Mỗi lệnh dưới đây chỉ tác động thư mục được ghi sau `-B`. Dấu nháy đơn quanh danh sách defaults của M0 giúp PowerShell truyền cả danh sách thành một đối số.

```powershell
idf.py -B build/native -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/native.defaults' build
python tools\verify_kernel.py build/native 0
idf.py -B build/domain build
python tools\verify_kernel.py build/domain 5
idf.py -B build/domain size
```

Nếu muốn kiểm tra từ đầu mà vẫn giữ build cũ, chọn thư mục chưa tồn tại, ví dụ `idf.py -B build/repro build` và `python tools\verify_kernel.py build/repro 5`. Khi cần chỉnh số vòng hoặc số khung, dùng `idf.py -B build/domain menuconfig`, tìm `MEMDOM_STRESS_ROUNDS` hoặc `MEMDOM_FRAMES` rồi build lại. Để so với log gốc, giữ 100 và 96 tương ứng.

### Kiểm tra bằng chứng trước khi nạp

| Tệp nằm trong `build/domain/` | Phải kiểm tra điều gì? |
|---|---|
| `sdkconfig` | Đúng target, hai lõi, PSRAM Octal, `CONFIG_FREERTOS_MEMDOM=y` và mode 5 |
| `kernel_src/idf-revision.txt` | Commit SDK đúng bản đã kiểm tra |
| `kernel_src/freertos.patch` | Diff sinh ra từ component gốc và mã trong repo |
| `compile_commands.json` | Đường dẫn biên dịch trỏ đến `kernel_src/freertos` cho `tasks.c`, `heap_idf.c` và `memdom.c` |
| `esp-idf/freertos/libfreertos.a` | Thư viện tĩnh của component |
| `os-btl.elf` và `os-btl.map` | Mã đã liên kết, địa chỉ symbol và thông tin phục vụ debug |
| `flash_args`, `bootloader/bootloader.bin`, `partition_table/partition-table.bin`, `os-btl.bin` | Tham số nạp và các ảnh sẽ được ghi xuống flash |

```powershell
Get-Content build\domain\kernel_src\idf-revision.txt
Select-String -Path build\domain\sdkconfig -Pattern '^CONFIG_FREERTOS_MEMDOM','^CONFIG_SPIRAM_MODE_OCT','^CONFIG_FREERTOS_HZ'
Select-String -Path build\domain\os-btl.map -Pattern '^\s*0x[0-9a-f]+\s+(pvMemDomainAlloc|xTaskCreatePinnedToCoreInDomain|vMemDomainBlock)\s*$'
Get-Content build\domain\flash_args
```

M0 chỉ cần đường `pvPortMalloc` gốc trong nhóm symbol được kiểm tra. M1–M2 có hai hàm miền nhưng không cần `vMemDomainBlock`. M3–M5 có đủ ba hàm mở rộng. Đường dẫn biên dịch và map chứng minh kernel nào đã được liên kết. Dòng `BOOT` và kiểm thử trên bo mới giúp kiểm tra firmware nào thực sự đang chạy.

### Nạp và thu log

Chọn đúng cổng. Bước nạp ghi đè firmware hiện tại. Đóng IDF Monitor, terminal nối tiếp hoặc lượt web đang giữ COM trước khi chạy.

```powershell
idf.py -B build/domain -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 45 --out build\m5-01.log
python tools\check_run.py build\m5-01.log
```

Lệnh `flash` dùng cấu hình phân vùng do IDF sinh. FreeRTOS nằm trong ảnh ứng dụng. Không có tệp kernel riêng cần nạp thêm. `--reset` tạo xung RTS để bắt đầu lượt mới. Đặt tên log khác cho lần tiếp theo vì công cụ mở file ở chế độ không ghi đè. Có thể dùng [giao diện web](03-demo.md) thay bước thu log.

### Kiểm thử độc lập với bo và thử tải kéo dài

Khi chưa có bo, kiểm tra các bản ghi đã lưu bằng lệnh sau. Đây là kiểm tra dữ liệu đã thu, không tạo ra phép đo mới.

```powershell
python tools\check_run.py results\kernel-M0.txt results\kernel-M1.txt results\kernel-M2.txt results\kernel-M3.txt results\kernel-M4.txt results\kernel-M5.txt results\kernel-stress.txt
```

Để lặp lại bài thử 100.000 lần đánh thức giữa hai lõi, dùng một thư mục riêng.

```powershell
idf.py -B build/stress -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/stress.defaults' build
python tools\verify_kernel.py build/stress 5
Select-String -Path build\stress\sdkconfig -Pattern '^CONFIG_MEMDOM_STRESS_ROUNDS='
idf.py -B build/stress -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 240 --out build\stress-01.log
python tools\check_run.py build\stress-01.log
Select-String -Path build\stress-01.log -Pattern 'cross_core_cycles=100000','END,PASS'
.\tools\build_demo.ps1 -Mode 5 -Port COM7 -Flash
```

Đối chiếu cả số vòng trong cấu hình và số vòng in ra. Kiểm tra log chung không tự phân biệt một bản M5 thông thường với M5 stress theo tên file. Sau khi hoàn tất, lệnh cuối quay về M5 dành cho demo.

## 6. Kiểm soát sai sót khi phát triển tiếp

| Dấu hiệu | Vị trí kiểm tra và hành động |
|---|---|
| Không nhận `idf.py` hoặc thiếu biến môi trường | Mở đúng PowerShell của IDF. Xác nhận `$env:IDF_PATH` và Python trước khi build |
| `Expected ESP-IDF v6.1` hoặc `Unexpected SDK source` | Kiểm tra commit và thay đổi trong SDK. Nếu chuyển phiên bản, đọc lại các vị trí ghép và chạy lại toàn bộ kiểm thử |
| `Wrong FreeRTOS component` | Kiểm tra đường dẫn component trong CMake và `compile_commands.json`. Build vào thư mục mới |
| Yêu cầu mode này nhưng verifier báo mode khác | Đọc `sdkconfig` trong đúng thư mục. Defaults không tự thay thế mọi giá trị đã lưu |
| M5 nhận BOOT nhưng `END,FAIL,preflight` | Kiểm tra số byte PSRAM, dòng cuối trước FAIL, T04, T24, T27 và POOL |
| Có `END,PASS` nhưng bỏ ảnh | So `submitted`, `processed`, `dropped` và `on_time`. Kiểm tra toàn vẹn và đánh giá chất lượng phục vụ là hai phép kiểm tra riêng |
| Muốn thay thuật toán | Giữ nguyên tải khi thay một biến, thu nhiều lượt, ghi lại mode, commit, cấu hình, kích thước khung, checksum và log gốc |

Trước khi chuyển giao, chạy `python tools\package_source.py` để tạo ZIP mã nguồn và manifest SHA-256. Gói có ba hướng dẫn cùng các log chuẩn, không kèm SDK, build cục bộ hay dữ liệu riêng của máy. Khi nghiên cứu lại allocator cũ, dùng lịch sử Git hoặc thư mục `regression/arena` trong repo.

## Tham khảo

- [Hệ thống build ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/build-system.html) trình bày project, component và giải quyết dependency.
- [Nguồn heap_idf.c đúng commit](https://github.com/espressif/esp-idf/blob/fff9895c82d744c7237be8847347bdd1b07c6643/components/freertos/heap_idf.c) và [tasks.c trước khi ghép thay đổi](https://github.com/espressif/esp-idf/blob/fff9895c82d744c7237be8847347bdd1b07c6643/components/freertos/FreeRTOS-Kernel/tasks.c) là hai điểm bắt đầu khi đọc diff.
- [Báo cáo thực nghiệm](../BUILD_VERIFICATION.md) tổng hợp số đo, chi phí CPU và giới hạn kết luận.
