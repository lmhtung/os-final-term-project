# 03 · Demo xử lý ảnh và đo nhiệt độ khi bộ nhớ chịu áp lực

[Trang chính](../README.md) · [Lý thuyết kernel](01-kernel-va-he-dieu-hanh.md) · [Cách build và nạp](02-trien-khai-kernel.md)

**Câu hỏi cho người xem.** Nếu bộ nhớ chỉ đủ giữ một số khung ảnh trong lúc bộ xử lý chưa kịp tiêu thụ, nên bỏ ngay yêu cầu tiếp theo hay cho bên tạo ảnh đợi? Khi đó, việc đo nhiệt độ định kỳ có còn đúng hạn? Khi nào cần tăng hoặc thu hẹp ngân sách ảnh?

Trên Windows, nhấp đúp [Mo-demo.cmd](../Mo-demo.cmd). Chọn **Phát lại** để xem hai bản ghi [M0](../results/board-01/ext-M0-01.txt) và [M5](../results/board-01/ext-M5-01.txt). Hai firmware chạy trên bo ở hai lượt riêng. Web đồng bộ mốc bắt đầu xử lý ảnh, hiển thị đúng các mẫu UART đã ghi và chỉ tô số ảnh bị bỏ khi có kết quả cuối. Không cần cắm bo khi xem lại.

**Ba điểm dừng để giải thích trước lớp**

1. **Khoảng giây thứ nhất** · Mỗi ảnh chiếm 512 KiB. A tạo ảnh nhanh hơn tốc độ lọc. M5 cho phép chờ và điều chỉnh hạn mức để nhận thêm ảnh.
2. **Sau 2,25 giây** · M0 đã kết thúc vì ứng dụng bỏ 79 ảnh khi xin bộ nhớ thất bại. M5 vẫn đang xử lý. Kết thúc sớm chưa nói lên tốc độ nếu lượng việc hoàn thành khác nhau.
3. **Sau 12,24 giây** · M5 xử lý đủ 96 ảnh. Cả hai đều đạt 100% đúng hạn cho B. Số bản tin của M5 nhiều hơn vì thời gian chạy dài hơn. Đồ thị cho thấy hạn mức tăng khi tải tăng, sau đó dòng `ACCOUNT` xác nhận trần về 2 MiB và A trả hết bộ nhớ.

Kéo xuống phần thử riêng về SRAM. Khi hệ thống chiếm gần hết SRAM, B xin bộ nhớ động thất bại 30/30 lần ở M0 và 0/30 lần ở M5. Kết quả này minh họa tác dụng của dự trữ. Trong tải ảnh, khả năng chờ đã có từ M3. Muốn đánh giá riêng hạn mức thích nghi, cần so M4 và M5.

## 1. Chạy nhanh trong buổi bảo vệ

### Khi bo đã có M5

1. Cắm cáp dữ liệu vào cổng **UART**. Đóng IDF Monitor bằng Ctrl+] và các ứng dụng đang chiếm cổng COM.
2. Mở ESP-IDF v6.1 PowerShell. Ví dụ dưới dùng đường dẫn và số COM của máy đã đo. Đổi theo máy của bạn.
3. Chạy các lệnh sau và giữ cửa sổ PowerShell mở.

```powershell
Set-Location B:\OS\os-btl
python -m serial.tools.list_ports -v
python tools\camera_demo.py --com COM7 --http-port 8765
```

4. Mở [http://127.0.0.1:8765/](http://127.0.0.1:8765/). Chọn COM7, dùng nút quét lại cạnh tên cổng nếu vừa cắm lại USB.
5. Bấm **Đo trên bo** một lần. Nút gửi yêu cầu đến Python, mở UART 115200 baud và tạo xung RTS. Bo chạy cấu hình đang nạp. Cột M0 ghi “Mẫu” là mốc từ bản ghi mở rộng khi so với tải dồn 96 ảnh.
6. Quan sát số khung, đồ thị PSRAM, số lần chờ và số mẫu B đúng hạn. Chờ web xác minh log. Chọn cột nhật ký rồi nhấn **Lưu log**.
7. Đóng tab khi xong và nhấn Ctrl+C trong PowerShell đang chạy máy chủ. Chương trình web chỉ lắng nghe trên địa chỉ máy cục bộ. Không cần mở đường hầm hay kết nối Internet.

### Khi chưa biết bo đang chứa firmware gì

Kiểm tra dòng `BOOT,mode=...` trong nhật ký. Nếu là firmware khác và muốn thay bằng M5, dừng lượt đo, đóng chương trình chiếm COM và chạy trong thư mục dự án.

```powershell
.\tools\build_demo.ps1 -Mode 5 -Port COM7 -Flash
```

Bước này ghi firmware xuống bo. Để xem bản gốc, dùng `-Mode 0`. Muốn đánh giá riêng điều chỉnh PSRAM, so `-Mode 4` với `-Mode 5`. Trình tự đầy đủ nằm trong [hướng dẫn triển khai](02-trien-khai-kernel.md).

### Khi không có trình duyệt

Dùng một trong hai cách dưới đây. Không mở cả hai cùng lúc.

- **Quan sát trực tiếp.** Chạy `idf.py -B build/domain -p COM7 monitor` trên bản M5. Nếu bỏ lỡ log khởi động, nhấn EN một lần. Trong lúc tải ảnh chạy, gõ `m` để kernel in bảng `memtop`: mỗi task một dòng, mỗi miền một dòng. Thoát bằng Ctrl+].
- **Ghi và kiểm tra tự động.** Công cụ sau gửi reset, ghi dữ liệu nối tiếp và đóng cổng khi nhận dòng kết thúc. Đổi tên file cho lượt tiếp theo.

```powershell
python tools\capture_serial.py --reset --port COM7 --seconds 45 --out build\bao-ve-01.log
python tools\check_run.py build\bao-ve-01.log
```

Nếu không có bo, có thể đọc [log M5](../results/kernel-M5.txt) và chạy `python tools\check_run.py results\kernel-M5.txt`. Khi thuyết trình cần nói rõ đó là dữ liệu đã ghi từ lần đo trước.

## 2. Bên trong bo đang chạy gì?

| Tác vụ | Lõi | Ưu tiên | Công việc | Tài nguyên đáng chú ý |
|---|---:|---:|---|---|
| `frames-A` | 0 | 4 | Tạo dữ liệu ảnh và gửi con trỏ vào queue | Queue trong SRAM, khung trong PSRAM |
| `sobel-A` | 1 | 4 | Tính biên ảnh, cập nhật mã kiểm và trả bộ đệm | Ba dòng × 1.024 byte SRAM |
| `telemetry-B` | 1 | 6 | Đọc nhiệt độ chip mỗi 10 ms, gửi và nhận gói qua queue nội bộ | Từ M4, yêu cầu SRAM nhỏ ưu tiên pool của B |
| `main_task` | 0 theo cấu hình đo | Theo IDF | Chạy kiểm tra, khởi động và đợi các thành phần kết thúc | Event group tĩnh và thống kê |

```mermaid
sequenceDiagram
    participant P as Producer A, lõi 0
    participant K as FreeRTOS và heap
    participant C as Sobel A, lõi 1
    participant B as Nhiệt độ B, lõi 1
    P->>K: Xin 512 KiB PSRAM
    K-->>P: Trả con trỏ ảnh
    P->>C: Chuyển con trỏ qua queue
    C->>C: Đọc từng dòng và tính Sobel
    P->>K: Xin khung tiếp theo khi chạm hạn mức
    K-->>P: Đưa vào Blocked nếu được phép chờ
    B->>K: Tới kỳ, xin bộ đệm nhỏ trong SRAM
    K-->>B: Cấp từ pool nếu còn khối phù hợp
    B->>B: Đọc cảm biến và kiểm tra gói nội bộ
    B->>K: Trả khối và đợi kỳ tiếp
    C->>K: Hoàn tất ảnh và trả 512 KiB
    K-->>P: Đưa về Ready để thử lại
```

Sơ đồ minh họa một lần chạm quota ở M5. Nhiều ảnh có thể đang chờ trong hàng đợi. B và Sobel dùng chung lõi 1 nên luân phiên thực thi. B không cần đợi Sobel hoàn tất toàn bộ ảnh mới được lên lịch.

### Ảnh đến từ đâu?

[generate_frame](../main/camera_demo.c) tạo mẫu xám xác định theo tọa độ và số thứ tự khung ngay trên chip. Mỗi khung có 1.024 × 512 pixel, mỗi pixel 1 byte. Tính ra một khung chiếm 524.288 byte, tương đương 512 KiB. Xử lý đủ 96 khung nghĩa là đi qua 48 MiB dữ liệu đầu vào theo thời gian. Bộ đệm được trả và tái sử dụng liên tục.

Sobel lấy lân cận 3 × 3 để tính biến thiên theo trục ngang và dọc. Consumer dùng ba dòng SRAM luân phiên, cộng độ lớn biên đã giới hạn vào mã kiểm. Kết quả chính là số khung hoàn tất và checksum. Giao diện không truyền video hay ảnh lọc biên qua UART. Không cần camera vật lý.

### Áp lực bộ nhớ được tạo như thế nào?

Producer tạo queue truyền khung có độ sâu 16 và thêm các queue tải. Mỗi queue tải có 64 phần tử × 128 byte, cộng chi phí cấu trúc quản lý. Các queue tải được giữ đến khi consumer hoàn thành. Vòng lặp chỉ tiếp tục khi còn hơn 48 KiB cộng 9 KiB dự tính cho yêu cầu kế tiếp, tối đa 40 queue. Đây là điều kiện dừng chủ động, không bảo đảm tuyệt đối RAM trống không bao giờ xuống dưới 48 KiB.

Với M5, 2 MiB ban đầu đủ phí cho 4 ảnh. Trần cứng 7,5 MiB đủ phí cho 15 ảnh cùng lúc nếu không có phí PSRAM khác trong A và backend còn khối phù hợp. Con số 16 là độ sâu queue, không phải số khung được cấp chắc chắn. Consumer trả ảnh sau mỗi lần xử lý. Nếu producer nhanh hơn, có thể xảy ra chờ ngay cả khi consumer trả khối đúng cách.

### B đang kiểm tra điều gì?

B đọc nhiệt độ của chip, không đo nhiệt độ phòng. Mỗi kỳ B tạo một queue và cấp bộ đệm gói nhỏ, gửi và nhận trong cùng task rồi trả tài nguyên. `delivered` đếm gói nhận thành công cục bộ. `on_time` đếm gói nhận trong tối đa 10 tick kể từ mốc dự kiến. Thời gian tải web hoặc độ trễ mạng không nằm trong phép đo. Giá trị nhiệt độ thay đổi theo điều kiện mỗi lượt.

## 3. Đọc bảng theo dõi theo thứ tự

| Thành phần | Cách đọc | Điều dễ hiểu sai |
|---|---|---|
| Nhãn M0–M5 | Đọc từ `BOOT` của firmware | Cổng COM không quyết định mode |
| Thanh SRAM | Chênh lệch so với RAM trống trong `INVENTORY` | Không phải toàn bộ dung lượng SRAM vật lý của chip |
| Thanh PSRAM | Chênh lệch phần trống so với lúc bắt đầu tải | Có thể khác phí của A vì cấu trúc quản lý và nguồn cấp khác |
| Vạch vàng | Trần PSRAM của A tại thời điểm lấy mẫu nếu có giới hạn | Trần cho phép khác số byte đang giữ |
| Trạng thái producer | `MEMWAIT_QUOTA` tại thời điểm lấy mẫu nghĩa là A đợi ngân sách | `OTHER` chỉ cho biết không mang lý do này, chưa xác định mọi trạng thái khác |
| Khung ảnh | `processed` trên số yêu cầu đặt trước | Thanh không đủ 100% có thể do bỏ khung |
| Tỷ lệ đúng hạn | `on_time / samples` | Đếm theo nhịp trên bo, không theo thời điểm trình duyệt vẽ lại |
| Nhật ký bên phải | Các dòng có cấu trúc do máy chủ chọn từ UART | Dùng capture khi cần cả log ROM và IDF |

Web cập nhật khi bo phát dòng `FRAME` ở khung đầu và ở các khung có số thứ tự chia hết cho 8. Số mẫu cảm biến có thể tăng hàng chục giữa hai lần vẽ. Đường nối các điểm trên đồ thị chỉ giúp theo dõi xu hướng. Điểm cuối được lấy trước khi trả khối ảnh cuối, nên cần xem `ACCOUNT` để xác nhận đã hoàn trả sau khi dọn bộ nhớ.

## 4. Giải mã một lượt M5

Các số sau lấy từ [kernel-M5.txt](../results/kernel-M5.txt). Chúng là mốc đối chiếu của một lượt trên bo thật. Số tick, độ trễ, nhiệt độ và số gói có thể thay đổi.

### Trước khi có ảnh

- `BOOT` cho biết mode, phiên bản IDF và FreeRTOS, số lõi, tần số tick, kích thước TCB và PSRAM.
- `KERNEL` ghi số byte metadata được đếm và dung lượng pool. `BENCH` đo 10.000 cặp thao tác cho mỗi dòng, theo chu kỳ CPU. `p50` là trung vị, `p99` là mốc phân vị 99%, `max` là mẫu lớn nhất của lượt.
- `CHECK,objects=PASS` kiểm tra các đối tượng FreeRTOS động và miền của task con. T04 thể hiện `xQueueCreate` bị từ chối dù khối SRAM lớn nhất còn 31.744 byte.
- `T24` ghi hết hạn sau 20 tick trong phép thử chủ động. `T27` kiểm tra xóa task đang chờ. `MEMTOP` cho biết task thử đang Blocked do quota. Các sự kiện này nằm trước phần tải ảnh.
- `POOL,initial=1,peak=16,fallbacks=1,final=1` cho thấy một khối đã dành cho TCB của B, pool đạt đủ 16 khối, yêu cầu kế tiếp thử đường thường, sau thu hồi còn lại khối của task thử. Khi task kết thúc, phần kiểm tra đợi thu hồi trước khi đặt lại thống kê.
- `INVENTORY` ghi 369.852 byte SRAM và 8.386.188 byte PSRAM trống ngay trước tải. `BURST` cho biết 36 queue tải, 1 yêu cầu bị từ chối, còn 62.276 byte SRAM.

### Trong khi chạy

| Mốc khung | Trần A | A đang giữ | Lần chờ tích lũy | Mẫu B đúng hạn |
|---:|---:|---:|---:|---:|
| 1 | 2 MiB | 2 MiB | 1 | 16/16 |
| 8 | 5,5 MiB | 5,5 MiB | 8 | 108/108 |
| 16 | 7,5 MiB | 7,5 MiB | 16 | 212/212 |
| 88 | 7,5 MiB | 4,5 MiB | 81 | 1.135/1.135 |
| 96 | 4 MiB | 0,5 MiB | 81 | 1.235/1.235 |

Dòng `FRAME` được in trước khi consumer trả khung đang xử lý. Vì vậy ở khung 96 vẫn còn 512 KiB. Dòng `ACCOUNT` sau khi dọn dẹp mới cho thấy trần cuối 2 MiB, `pending=0` và `live=0`.

### Khi kết thúc

| Chỉ số | Cách đối chiếu |
|---|---|
| `submitted=96,processed=96,dropped=0` | Khung đã gửi bằng khung xử lý, cộng số bỏ bằng số yêu cầu |
| `elapsed_us=12345083,fps=7.78` | 96 chia cho 12,345083 giây. Thời gian gồm cả chờ, đồng bộ và xử lý trong lượt tải |
| `checksum=542cb83c` | Mã kiểm tham chiếu của 96 khung mặc định đủ và đúng thứ tự. Không dùng cùng giá trị nếu thay đầu vào |
| `waits=81,wait_ticks=8412,timeouts=0` | Producer chờ tổng cộng 8.412 tick, phần này chồng lấp xử lý của consumer. Không cộng thêm vào 12,345 giây |
| `grow=11,shrink=8,limit_final=2097152` | Bước thường 512 KiB. Lần cuối có thể đưa trần thẳng về sàn nên số lần tăng và giảm không cần bằng nhau |
| `samples=1235,delivered=1235,on_time=1235` | Mọi mẫu trong lượt đều nhận đúng hạn. `worst_ticks=1` là độ trễ lớn nhất trong số gói nhận được |
| `pool_hits=1235` trong `TEMP` | Đếm gói cảm biến dùng pool, không phải tổng mọi lệnh cấp phát của B |

**Có hai câu hỏi độc lập.** `END,PASS` cho biết firmware hoàn tất các kiểm tra của lượt. `complete_and_on_time=yes` do công cụ trên PC tính thêm khi xử lý đủ yêu cầu và mọi mẫu đúng hạn. M0 có thể in `END,PASS` đồng thời có `complete_and_on_time=no`.

## 5. Kịch bản thuyết trình trong 5 phút

| Thời gian | Thao tác | Luận điểm có bằng chứng |
|---|---|---|
| 0–1 phút | Mở [M0](../results/kernel-M0.txt) và [M2](../results/kernel-M2.txt), chỉ `IMAGE` và T04 | M0 và M2 đều xử lý 17/96. Hạn mức ngăn vượt ngân sách nhưng chưa giải quyết việc bỏ ảnh |
| 1–2 phút | Chạy M5, quan sát A đang chờ và số mẫu B tăng | Producer chờ có điều kiện. Consumer vẫn trả khung và B vẫn được lên lịch |
| 2–3 phút | Đối chiếu [M3](../results/kernel-M3.txt), [M4](../results/kernel-M4.txt) và [M5](../results/kernel-M5.txt) | Ngay từ M3 đã xử lý đủ 96 khung. M4 có dự trữ. M5 thay đổi ngân sách theo tải |
| 3–4 phút | Mở [memdom_tasks.inc](../kernel/memdom_tasks.inc) và [memdom.c](../kernel/memdom.c) | Chỉ nơi đăng ký chờ, nơi hoàn phí và đánh thức. Mở [log stress](../results/kernel-stress.txt) nếu được hỏi về hai lõi |
| 4–5 phút | Xem [bảng chi phí](../BUILD_VERIFICATION.md) | Nêu chi phí TCB, chu kỳ CPU và giới hạn về hiệu năng, deadline |

### Những câu hỏi thường gặp

**Vì sao M0 mất khoảng 2,16 giây, còn M5 hơn 12 giây?** M0 hoàn thành 17 ảnh và bỏ 79. M5 làm đủ 96 ảnh. Để đánh giá cần so cả khối lượng công việc hoàn thành và khung mỗi giây. Trong lượt ghi lại, M0 đạt 7,87 khung/s và M5 đạt 7,78 khung/s.

**Nếu chỉ cần chờ thì vì sao dùng Adaptive?** M3 giải quyết bỏ ảnh trong tải này. M5 cho phép khởi đầu với ngân sách nhỏ, tăng khi producer cần và thu lại khi hết tải. Ở khung 8, M4 giữ 7,5 MiB còn M5 giữ 5,5 MiB. Cả hai cùng đạt đỉnh 7,5 MiB. Muốn kết luận tiết kiệm bộ nhớ trên toàn lượt cần lấy mẫu dày và so tích phân mức dùng theo thời gian.

**Có thể dùng hàng đợi hữu hạn và tái sử dụng bộ đệm ở ứng dụng không?** Có. Đó là đối chứng bổ sung hợp lý. Đóng góp riêng của đồ án là kiểm soát cả đối tượng FreeRTOS động tại cổng heap và ghi nhận lý do chờ trong kernel. Bài đo hiện tại chưa chứng minh mọi ứng dụng đều cần sửa kernel.

**B đã được bảo vệ tốt hơn chưa?** Có bằng chứng B thực sự dùng pool và pool có đường dự phòng. Cả sáu cấu hình đều đạt 100% mẫu đúng hạn trong các lượt đã ghi. Cần gây cạnh tranh SRAM tập trung vào nhu cầu của B và lặp nhiều lượt M3/M4 để đánh giá mức cải thiện.

**Đã dùng hết hiệu năng của RAM chưa?** Đỉnh ảnh là 7,5/8 MiB, tương đương 93,75% dung lượng vật lý. Chênh lệch SRAM lấy mẫu là 307.576/369.852 byte, khoảng 83,2% số byte trống ban đầu. Đây là mức sử dụng dung lượng. Băng thông đọc, ghi, tác động của cache và độ bận từng lõi cần phép đo riêng.

## 6. Xử lý sự cố tại chỗ

| Hiện tượng | Làm theo thứ tự |
|---|---|
| Không thấy COM | Kiểm tra cáp dữ liệu và cổng UART, xem Device Manager, chạy `python -m serial.tools.list_ports -v` rồi quét lại |
| Access is denied | Thoát monitor bằng Ctrl+], đóng ứng dụng nối tiếp khác, đợi lượt trước trả cổng rồi thử lại |
| Trang không mở hoặc cổng HTTP đã bận | Kiểm tra terminal của Python. Có thể dùng `--http-port 8766` và mở đúng địa chỉ `http://127.0.0.1:8766/` |
| Web nhắc firmware camera hoặc thấy `CAMERA_DEMO_READY` | Bo còn giao thức khác. Dùng script M5 kèm `-Flash` rồi mở lại lượt đo |
| Chờ BOOT quá lâu | Kiểm tra cổng và 115200 baud. Nếu mạch không tự reset bằng RTS, bấm EN một lần ngay sau khi bắt đầu đo |
| Dừng giữa lượt hoặc thấy reset | Lưu log thô với công cụ capture, kiểm tra nguồn USB, PSRAM, dấu hiệu panic và boot lặp. Không nhấn EN liên tục |
| `END,FAIL,preflight` | Tìm kích thước PSRAM và phép thử cuối đã in. Không dùng kết quả một lượt chưa qua preflight |
| `END,FAIL,workload` | Đọc `ACCOUNT`, `IMAGE`, `TEMP` nếu có, kiểm tra lỗi cảm biến, số khung, thu hồi và thông báo heap của firmware |
