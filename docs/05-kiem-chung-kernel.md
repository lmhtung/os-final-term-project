# 05 · Kiểm chứng kernel: ca kiểm thử, bằng chứng và phạm vi

[Trang chính](../README.md) · [Phần mở rộng](04-mo-rong-kernel.md) · [Quy trình đo trên bo](06-quy-trinh-do-tren-bo.md)

**Trạng thái số liệu.** Mọi kết quả chạy trong trang này lấy từ máy ảo QEMU của Espressif. Chúng cho biết cơ chế đúng hay sai, không cho biết tốc độ trên chip. Các bằng chứng ở mục 4 và 5 lấy từ mã đã biên dịch nên không phụ thuộc vào máy ảo.

Trang này trả lời bốn câu hỏi:

1. Từng ca T01–T28 của bản kế hoạch đang ở đâu?
2. Bộ kiểm thử có bắt được lỗi thật không?
3. Làm sao biết kernel thật sự bị thay đổi, và chỉ thay đổi khi bật tính năng?
4. Phần bộ nhớ nào vẫn nằm ngoài tầm kiểm soát?

## 1. Bản đồ các ca T01–T28

Mỗi ca in một dòng `Txx,...,result=PASS` qua UART. [check_run.py](../tools/check_run.py) từ chối log thiếu ca, thừa ca hoặc có ca hỏng.

| Ca | Nội dung kiểm tra | Từ mode | Nơi kiểm tra |
|---|---|---|---|
| T01 | Task con kế thừa miền. A bị từ chối cả 4 lần xin tạo task ở SYSTEM, B hoặc miền không tồn tại | M1 | `T01` |
| T02 | SYSTEM tạo task của B trên lõi kia, 200 vòng: stack, TCB và lần cấp phát đầu tiên đều tính cho B | M1 | `T02` |
| T03 | Tạo task thất bại ở bước stack, TCB hoặc bản ghi: không có task nào xuất hiện, phí về như cũ | M2 | `T03` |
| T04 | A đầy hạn mức thì bị từ chối, cùng lúc B vẫn tạo đủ 7 loại đối tượng | M2 | `T04`, `T04B` |
| T05 | A tạo, B xóa: phí hoàn về A, sổ của B không đổi | M1 | `T05` |
| T06 | Task tự xóa, bị xóa từ task khác và từ lõi khác, 200 vòng | M1 | `T06` |
| T07 | 7 loại đối tượng của FreeRTOS khi hết ngân sách, gồm trường hợp cấp được nửa đầu rồi thất bại | M2 | `T07` |
| T08 | Cấp phát trước khi scheduler chạy | M0 | Mọi lượt khởi động. Chưa có ca riêng |
| T09 | SRAM và PSRAM đúng vùng địa chỉ, không âm thầm đổi loại RAM | M1 | `T09` |
| T10 | Bộ đệm dùng được cho DMA và được tính phí | M1 | `T10`. API không có tham số căn chỉnh |
| T11 | Phí đúng bội số 16 byte ở 9 kích thước biên, trả về NULL khi xin 0 byte | M1 | `T11` |
| T12 | SYSTEM vét sạch heap chung, B vẫn nhận đủ các khối pool còn lại | M4 | `T12` |
| T13 | Không chồng lấn vùng nhớ | M1 | Mẫu dữ liệu trong `T17`. Dự án chỉ có một heap vật lý |
| T14 | Realloc | — | **Không áp dụng**: API của miền không có realloc |
| T15 | Trả con trỏ của SYSTEM, trả con trỏ giữa khối pool, trả hai lần | M1, pool từ M4 | `T15` |
| T16 | Đối tượng tĩnh không bị tính phí, vùng nhớ của người gọi không bị trả nhầm | M1 | `T16` |
| T17 | 4 task trên hai lõi, có task ghim và không ghim, mỗi task 10.000 thao tác, kiểm tra dữ liệu và trần | M1, ngân sách sát trần từ M2 | `T17` |
| T18 | Thứ tự khóa | — | Đọc mã: `heap_caps_malloc`, `heap_caps_free` và in log đều nằm ngoài khóa kernel. Chưa có công cụ kiểm tra tự động |
| T19 | Trần thích nghi không dao động khi dùng quanh ngưỡng 50%, dữ liệu còn nguyên | M5 | `T19` |
| T20 | Bộ đọc log từ chối log hỏng | — | [test_check_run.py](../tools/test_check_run.py) |
| T21 | Bản vá được liên kết thật và tắt được | — | Mục 4 |
| T22 | Bên nhận chậm rồi hồi phục | M0 | Tải `W2`, mục 6 |
| T23–T25, T27, T28 | Hành vi chờ trong scheduler | M3 | [Trang 04, mục 4](04-mo-rong-kernel.md) |
| T26 | Hai lõi đua nhau đúng lúc task sắp vào hàng chờ, 20.000 vòng, không mất lần đánh thức nào | M3 | `T26` |

Một ca cũ không còn đủ mạnh. Bài đánh thức chéo lõi lúc khởi động chỉ trả bộ nhớ **sau khi** thấy task kia đã Blocked, nên không bao giờ chạm vào khe hẹp giữa lúc kiểm tra ngân sách và lúc vào hàng chờ. Ca `T26` mới để cả hai lõi trễ ngẫu nhiên quanh khe đó. Khoảng một nửa số vòng task phải chờ thật, nửa còn lại bộ nhớ về trước.

## 2. Kiểm thử bộ kiểm thử

Một bộ test luôn báo đạt thì không chứng minh được gì. [fault_injection.py](../tools/fault_injection.py) sửa hỏng kernel theo 16 cách, mỗi lần một lỗi, rồi chạy lại toàn bộ.

| # | Lỗi đưa vào kernel | Kết quả | Ca bắt được |
|---|---|---|---|
| 0 | Không có lỗi (đối chứng) | Đạt | |
| 1 | Phí hoàn về task trả bộ nhớ thay vì chủ sở hữu | Bị bắt | Kiểm tra đối tượng lúc khởi động |
| 2 | Cấp phát thất bại nhưng không trả bản ghi | Bị bắt | Kiểm tra rò rỉ sau mỗi bước |
| 3 | Task mới luôn thuộc SYSTEM | Bị bắt | Kiểm tra trước khi chạy demo |
| 4 | A được tạo task ở miền khác | Bị bắt | `T01` |
| 5 | Nhận con trỏ nằm giữa một khối pool | Bị bắt | `T15` |
| 6 | Trả một khối pool hai lần | Bị bắt | `T15` |
| 7 | Pool của B phục vụ cả A | Bị bắt | `T03` |
| 8 | Phí không làm tròn lên 16 byte | Bị bắt | `T09` |
| 9 | A và B dùng chung toàn bộ bản ghi | Bị bắt | `T03` |
| 10 | Trả bộ nhớ nhưng không đánh thức task chờ | Bị bắt | Kiểm tra task sót sau mỗi bước |
| 11 | Ưu tiên được cho mượn không bao giờ trả lại | Bị bắt | `INVERSION` |
| 12 | Trần thích nghi co lại mà không có khoảng đệm | Bị bắt | `T19` |
| 13 | Xét ngân sách mà bỏ qua phần `pending` | Bị bắt | `T17` |
| 14 | PSRAM bị tính vào SRAM | Bị bắt | Kiểm tra trước khi chạy demo |
| 15 | Không công bố lý do chờ | Bị bắt | `T27` |
| 16 | Nhả khóa giữa lúc kiểm tra và lúc chờ | Bị bắt | `T26` |

Lần đầu, hai lỗi đã **lọt qua**: bỏ qua phần `pending` khi xét ngân sách và nhả khóa giữa lúc kiểm tra và lúc chờ. Vì vậy `T17` có thêm lượt chạy với ngân sách sát trần, và `T26` được viết mới. Sau đó, khi `T17` được thêm task không ghim lõi, lỗi 13 lại lọt qua vì hai task của A không còn chạy đồng thời. Bài học là phải chạy lại công cụ này **mỗi lần sửa bộ test**. Bảng trên là kết quả với phiên bản cuối.

Bộ đọc log cũng được thử theo cách đó: xóa, nhân đôi hoặc đổi `PASS` thành `FAIL` ở **từng dòng** của từng log mẫu, cắt log ở mọi vị trí, đổi nhãn mode, ghép hai lượt. Các phép thử này làm lộ những chỗ bộ đọc cũ bỏ qua: mất các dòng `CAPS`, `W1`, `W3`, `BURST`, `FRAME`, hoặc một log M3 bị đổi nhãn thành M1. Tất cả giờ đều bị từ chối.

```powershell
python -m unittest discover -s tools
```

## 3. Kết quả loạt chạy

Ngày 2026-12-19, ESP-IDF v6.1.1, chạy bằng [campaign.py](../tools/campaign.py): 7 mode × 2 tải × 10 lượt = **140 lượt, tất cả đều đạt**. Thứ tự các mode được xáo lại ở mỗi vòng. Ô "a/b" là số mẫu lỗi trên tổng số mẫu, cộng qua 10 lượt.

| Mode | Lượt đạt | Khung ảnh xử lý | B thất bại, A giữ SRAM | B thất bại, SYSTEM giữ SRAM | Đối chứng: B không cấp phát | Task ưu tiên cao phải chờ (tick) |
|---|---:|---:|---:|---:|---:|---:|
| M0 | 10 | 15–18/96 | 300/300 | 300/300 | 0/300 | — |
| M1 | 10 | 15–17/96 | 300/300 | 300/300 | 0/300 | — |
| M2 | 10 | 15–17/96 | 0/300 | 300/300 | 0/300 | — |
| M3 | 10 | 96/96 | 0/300 | 300/300 | 0/300 | 312 |
| M4 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 312–313 |
| M5 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 312 |
| M6 | 10 | 96/96 | 0/300 | 0/300 | 0/300 | 12–13 |

Cả 8 tiêu chí hành vi B0–B7 đều đạt, xem [VERDICT.md](../results/qemu/VERDICT.md). Ngưỡng được chốt trước loạt này, nhưng sau khi đã thấy các lượt thử trên QEMU. Vì vậy trên QEMU chúng có giá trị như kiểm tra hồi quy, không phải dự đoán độc lập. Năm tiêu chí về chi phí chỉ tính trên bo nên còn để trống.

- **Cột đối chứng** tách hai nguyên nhân. B ở đây làm cùng công việc, cùng ưu tiên, nhưng không cấp phát gì trong lúc chạy. Nó không lỗi lần nào, nên phần lỗi ở các cột bên trái đến từ bộ nhớ chứ không đến từ tranh chấp CPU.
- **`T26`**: 800.000 vòng đua trong 40 lượt, 53–54% số vòng task phải chờ thật, 0 lần mất đánh thức. Một [lượt riêng 100.000 vòng](../results/qemu/stress-M6.txt) ở M6 cũng đạt.
- **`T17`**: 2.187.331 lần cấp phát có kiểm tra dữ liệu, 27.664 lần bị từ chối khi ngân sách sát trần, 0 khối hỏng, 0 lần vượt trần.
- **`MIX`**: 960.000 vòng ngẫu nhiên, 0 lần sai ưu tiên.

## 4. Bằng chứng kernel đã thay đổi

Các lệnh dưới đây dùng những bản build mà [campaign.py](../tools/campaign.py) tạo ra khi đo trên bo.

In lại toàn bộ bằng [kernel_evidence.py](../tools/kernel_evidence.py):

```powershell
python tools\kernel_evidence.py --native build\board-ext-M0 --idf $env:IDF_PATH build\board-ext-M1 build\board-ext-M5 build\board-ext-M6
```

**Các tệp của `components/freertos` khác với ESP-IDF v6.1.1:**

| Tệp | Thêm | Bớt | Vai trò |
|---|---:|---:|---|
| CMakeLists.txt | 3 | 0 | thêm `memdom.c` vào bản build |
| FreeRTOS-Kernel/include/freertos/FreeRTOS.h | 8 | 0 | giữ `StaticTask_t` khớp với TCB |
| FreeRTOS-Kernel/include/freertos/task.h | 4 | 0 | K5: thêm miền và lý do chờ vào `TaskStatus_t` |
| FreeRTOS-Kernel/tasks.c | 54 | 1 | K1, K3, K5, M6: TCB, vòng đời task, ưu tiên |
| Kconfig | 20 | 0 | công tắc tính năng |
| esp_additions/idf_additions.c | 33 | 22 | K2: API `WithCaps` |
| esp_additions/idf_additions_event_groups.c | 11 | 3 | K2: API `WithCaps` |
| heap_idf.c | 11 | 0 | K2: `pvPortMalloc`, `vPortFree` |
| memdom_tasks.inc (mới) | 226 | 0 | K1, K3, M6: danh sách chờ, đánh thức |
| memdom.c (mới) | 317 | 0 | K2, K4, M5: sổ phí, pool, trần thích nghi |
| esp_additions/include/freertos/memdom.h (mới) | 62 | 0 | API của miền |
| **Tổng: 11 tệp** | **749** | **26** | |

**Kích thước TCB đọc từ thông tin debug của firmware:**

| Bản build | `TCB_t` | `StaticTask_t` |
|---|---:|---:|
| M0 | 108 | 108 |
| M1–M5 | 120 | 120 |
| M6 | 128 | 128 |

**Tắt tính năng thì trở về bản gốc.** Công cụ biên dịch từng tệp đã vá và tệp gốc của IDF với cùng lệnh, ở cấu hình M0, rồi so toàn bộ mã máy, dữ liệu và thông tin liên kết. Cả 4 tệp C trùng khít. Chỉ `__LINE__` và `__FILE__` được cố định, vì bản vá làm dịch số dòng. Làm cùng phép so với bản bật M5 thì cả 4 tệp đều khác, nên phép so có khả năng phát hiện khác biệt.

Kết quả này thay cho yêu cầu "số đo trùng với M0" trong đề xuất, và mạnh hơn: mã máy giống nhau thì không cần đo để biết nó chạy như nhau.

## 5. Kiểm toán: ai cấp phát ngoài cổng kernel

Miền chỉ tính phí những gì đi qua `pvPortMalloc` hoặc `pvMemDomainAlloc`. [audit_allocations.py](../tools/audit_allocations.py) đọc link map và bảng relocation để liệt kê **mọi hàm có trong firmware** gọi thẳng bộ cấp phát bên dưới.

Trong firmware demo M5 có **19 hàm** như vậy, đều thuộc driver và thư viện hệ thống:

| Thành phần | Hàm | Dùng để |
|---|---|---|
| Thư viện C (`libc.a`) | `strdup`, `__bufio_buffer_allocate_locked` | Bộ đệm in của `printf`, sao chép chuỗi |
| Driver cảm biến nhiệt (`libesp_driver_tsens.a`) | `temperature_sensor_install` | Cài driver. `main` gọi trước khi tạo task của A và B |
| Phần cứng (`libesp_hw_support.a`) | `esp_intr_alloc_info`, `get_desc_for_int`, `rtc_isr_register` | Đăng ký ngắt |
| Thư viện C của IDF (`libesp_libc.a`) | `__wrap___bufio_setvbuf`, `calloc`, `malloc`, `esp_libc_init` | `malloc` và `calloc` chuẩn. Ứng dụng gọi `malloc` thì sẽ ra ngoài sổ theo đường này |
| Bộ nhớ ảo (`libesp_mm.a`) | `esp_mmu_map_virt` | Ánh xạ flash và PSRAM |
| Bảng phân vùng flash (`libesp_partition.a`) | `ensure_partitions_loaded`, `esp_partition_find` | Đọc bảng phân vùng |
| Hệ thống (`libesp_system.a`) | `add_entry`, `esp_task_wdt_init` | Watchdog của task |
| mbedTLS (`libmbedtls.a`) | `esp_mbedtls_mem_calloc` | Mã hóa |
| pthread (`libpthread.a`) | `pthread_mutex_init` | Mutex kiểu POSIX |
| Flash (`libspi_flash.a`) | `spi_flash_mmap`, `get_buffer_malloc` | Đọc và ánh xạ flash |

Giới hạn của phép kiểm toán: nó không thấy lời gọi qua con trỏ hàm, và kết quả chỉ đúng với firmware này. Thêm Wi-Fi hay driver camera thì phải chạy lại.

Trong lúc tải ảnh chạy, phần SRAM nằm ngoài A và B đứng yên ở **24.488 byte** qua cả ba lần in `memtop` của một lượt thử. Con số này gồm bộ nhớ của SYSTEM và phần cấp phát thẳng. Như vậy trong demo này, A và B không âm thầm lấy thêm bộ nhớ ngoài sổ.

## 6. W2: bên nhận chậm rồi hồi phục

Camera phát một ảnh mỗi 200 ms. Từ ảnh 24 đến 35, bên nhận chậm thêm 600 ms mỗi ảnh. Thời gian chờ bộ nhớ tối đa là 1.000 ms.

| Mode | Lượt | Ảnh xử lý | Ảnh bị bỏ | A chờ bộ nhớ (ms) | Ảnh trễ nhất (ms) | Hồi phục sau (ms) | B đúng hạn |
|---|---:|---:|---:|---:|---:|---:|---:|
| M0 | 10 | 132–133/144 | 11–12 | 0 | 4.951–5.059 | 162–205 | 28.824/28.824 |
| M1 | 10 | 132–133/144 | 11–12 | 0 | 4.968–5.051 | 155–206 | 28.827/28.827 |
| M2 | 10 | 132–133/144 | 11–12 | 0 | 4.935–5.060 | 155–181 | 28.825/28.825 |
| M3 | 10 | 144/144 | 0 | 3.126–3.268 | 4.958–5.048 | 270–313 | 28.825/28.825 |
| M4 | 10 | 144/144 | 0 | 3.099–3.262 | 4.948–5.045 | 260–311 | 28.826/28.826 |
| M5 | 10 | 144/144 | 0 | 6.200–6.377 | 4.937–5.050 | 261–311 | 28.821/28.821 |
| M6 | 10 | 144/144 | 0 | 6.189–6.361 | 4.937–5.041 | 262–303 | 28.824/28.824 |

- **M0–M2 mất 11–12 ảnh** mỗi lượt, vì A bỏ ảnh ngay khi heap hết chỗ (M0, M1) hoặc khi chạm hạn mức (M2). **M3–M6 không mất ảnh nào**: A chờ tới khi bên nhận trả bộ nhớ.
- **Cái giá là thời gian A bị chặn**: khoảng 3,2 giây ở M3–M4 và 6,3 giây ở M5–M6, trong một lượt dài gần 29 giây. M5 và M6 chờ lâu gấp đôi vì trần thích nghi bắt đầu từ 2 MiB, nên A chạm trần sớm hơn. Ở tải này, trần thích nghi **không mang lại lợi ích đo được** so với M4.
- Các mode có chờ hồi phục chậm hơn khoảng 100 ms, vì phải xử lý cả những ảnh mà M0–M2 đã bỏ. Ảnh trễ nhất như nhau, gần 5 giây, do khoảng 15 ảnh tồn đọng lấp đầy 7,5 MiB PSRAM quyết định.
- B đúng hạn ở mọi mode, kể cả M0. Tải W2 **không** chứng minh được lợi ích của dự trữ cho B. Bằng chứng đó nằm ở `HOARD`.

Các khoảng thời gian trên là của máy ảo. Thứ cần đo lại trên bo là chính các con số này.

## 7. Lệnh `memtop`

Mở `idf.py -p COM7 monitor` và gõ phím `m` trong lúc demo chạy tải ảnh. Kernel trả về một dòng cho mỗi task và một dòng cho mỗi miền:

```text
KEY,m,uptime_ticks=1281
TASK,name=sobel-A,domain=A,state=Ready,prio=4,base=4,reason=-
TASK,name=main,domain=SYSTEM,state=Running,prio=1,base=1,reason=-
TASK,name=IDLE0,domain=SYSTEM,state=Ready,prio=0,base=0,reason=-
TASK,name=IDLE1,domain=SYSTEM,state=Ready,prio=0,base=0,reason=-
TASK,name=frames-A,domain=A,state=Blocked,prio=4,base=4,reason=MEMWAIT_QUOTA
TASK,name=telemetry-B,domain=B,state=Blocked,prio=6,base=6,reason=-
TASK,name=Tmr Svc,domain=SYSTEM,state=Blocked,prio=1,base=1,reason=-
TASK,name=ipc0,domain=SYSTEM,state=Suspended,prio=24,base=24,reason=-
TASK,name=ipc1,domain=SYSTEM,state=Suspended,prio=24,base=24,reason=-
DOMAIN,id=A,bank=SRAM,used=310176,limit=311296,peak=310176,quota=1,no_block=0,waits=0,wait_ticks=0
DOMAIN,id=B,bank=SRAM,used=4096,limit=24576,peak=4096,quota=0,no_block=0,waits=0,wait_ticks=0
DOMAIN,id=SYSTEM,bank=SRAM,used=24488,free=60676,largest=31744
DOMAIN,id=A,bank=PSRAM,used=7864320,limit=7864320,peak=7864320,quota=16,no_block=0,waits=16,wait_ticks=140
DOMAIN,id=B,bank=PSRAM,used=0,limit=7864320,peak=0,quota=0,no_block=0,waits=0,wait_ticks=0
DOMAIN,id=SYSTEM,bank=PSRAM,used=112,free=521808,largest=516096
```

Đây là một lượt M5 trên QEMU. Dòng `frames-A` cho thấy task đang `Blocked` với lý do `MEMWAIT_QUOTA`, điều không thể có nếu kernel chưa được sửa.

Lệnh chỉ được đọc trong lúc tải ảnh chạy. Một task ưu tiên 1 của SYSTEM kiểm tra phím mỗi 100 ms, nên câu trả lời có thể đến trễ khi lõi 0 bận.

## 8. Chưa làm

1. **Đo trên bo.** Xem [quy trình](06-quy-trinh-do-tren-bo.md).
2. **T08 và T18** chưa có ca tự động riêng. **T14** không áp dụng.
3. **So sánh "đánh thức một" với "đánh thức tất cả"** trong đề xuất chưa làm.
4. **Viết lại báo cáo cuối kỳ** cần số đo mới trên bo.
