# 01 · Từ phần cứng đến hệ điều hành

[Trang chính](../README.md) · [Đọc trước — Tổng quan đề tài](00-tong-quan.md) · [Triển khai kernel](02-trien-khai-kernel.md) · [Demo](03-demo.md)

**Tình huống xuyên suốt.** ESP32-S3 đang lọc ảnh. Tác vụ tạo ảnh cần thêm 512 KiB, trong khi tác vụ đo nhiệt độ đến kỳ chạy tiếp theo. Ai quyết định tác vụ nào được dùng CPU? Ai quyết định 512 KiB có được cấp không? Khi một khung được trả, làm sao cho tác vụ đang đợi chạy tiếp đúng tại lệnh đã dừng?

Ba câu hỏi tương ứng với **lập lịch**, **quản lý tài nguyên** và **chuyển ngữ cảnh**. Đây là điểm nối giữa lý thuyết hệ điều hành và mã nguồn của đồ án.

## 1. Phân biệt phần cứng, kernel và ứng dụng

| Thành phần | Trách nhiệm | Ví dụ trên bo |
|---|---|---|
| Phần cứng | Thực thi lệnh, phát ngắt, cung cấp vùng nhớ và ngoại vi | Hai lõi Xtensa, timer, SRAM, flash, PSRAM, UART |
| Mã khởi động | Đưa chip về trạng thái chạy được chương trình đã chọn | ROM, bootloader cấp hai, mã khởi tạo của IDF |
| Kernel hay nhân | Quản lý tác vụ, lịch chạy, đồng bộ, thời gian và các yêu cầu tài nguyên | TCB, danh sách Ready, queue, timeout, lớp quản lý miền của dự án |
| Port kiến trúc | Nối logic kernel với cách CPU lưu thanh ghi, xử lý ngắt và đổi stack | `portable/xtensa/port.c` và `portasm.S` |
| Dịch vụ nền tảng | Cung cấp thư viện và driver cho ứng dụng | Heap theo capability, driver nhiệt độ, bộ đếm thời gian |
| Ứng dụng | Chọn công việc, dữ liệu, chu kỳ và cách xử lý lỗi | Tạo ảnh, Sobel, gói nhiệt độ, in kết quả |
| Công cụ trên PC | Biên dịch, nạp, quan sát và kiểm tra dữ liệu | CMake, Ninja, esptool, Python và trình duyệt |

Trên máy tính, một hệ điều hành thường có nhân, tiến trình, bộ nhớ ảo, hệ thống tệp, dịch vụ và giao diện. Trên vi điều khiển, một RTOS có thể triển khai tập chức năng nhỏ hơn. Trong đồ án này, FreeRTOS và ứng dụng liên kết trong cùng firmware. Tác vụ có stack và trạng thái riêng nhưng cùng truy cập không gian địa chỉ của ứng dụng. Miền A/B là quy tắc tính tài nguyên trong phần mềm. Một con trỏ sai vẫn có thể làm hỏng dữ liệu của tác vụ khác.

**Thời gian thực** đặt ra yêu cầu về thời điểm hoàn thành. Nếu B phải trả kết quả mỗi 10 ms thì số ảnh xử lý mỗi giây cao vẫn không đủ để kết luận B đúng hạn. Cần đo cả độ trễ so với lịch dự kiến và số lần bỏ lỡ.

## 2. Nếu bắt đầu từ một vòng lặp đơn

Giả sử chương trình lần lượt tạo một ảnh, lọc toàn ảnh rồi đọc nhiệt độ. Nếu phần xử lý ảnh mất hơn 10 ms, vòng lặp sẽ quay lại cảm biến quá muộn. Có thể chia nhỏ ảnh và kiểm tra đồng hồ sau mỗi dòng. Khi thêm giao tiếp, hàng đợi và nhiều thời hạn, người viết vòng lặp phải tự quản lý trạng thái dở dang của mọi công việc.

Một nhân tối thiểu có thể hình thành theo các mốc sau. Đây là lộ trình học thiết kế nhân. Cột cuối cho biết phần tương ứng mà IDF và đồ án đang sử dụng.

| Mốc tự xây | Cần viết hoặc cấu hình | Dấu hiệu kiểm chứng | Tương ứng trên ESP32-S3 |
|---|---|---|---|
| 1. Chạy lệnh đầu tiên | Liên kết mã vào đúng vùng nhớ, đặt điểm vào và stack ban đầu, khởi tạo dữ liệu tĩnh | In được một ký tự sau mỗi reset, biến tĩnh có giá trị mong đợi | ROM, bootloader, startup và linker script của IDF |
| 2. Có thời gian | Thiết lập timer, vector ngắt, bộ đếm tick và cách xác nhận ngắt | Tick tăng đều mà vòng lặp chính vẫn chạy | Timer hệ thống và port FreeRTOS |
| 3. Có tác vụ | Tạo TCB, cấp stack, dựng khung thanh ghi ban đầu chứa địa chỉ hàm và đối số | Hai hàm giữ được biến cục bộ riêng qua nhiều lần nhường CPU | `tasks.c` và port Xtensa |
| 4. Chuyển ngữ cảnh | Lưu ngữ cảnh tác vụ cũ, chọn tác vụ tiếp theo, phục hồi stack và thanh ghi | A và B luân phiên, tiếp tục tại đúng lệnh | Port kiến trúc và `vTaskSwitchContext` |
| 5. Lập lịch có ưu tiên | Danh sách sẵn sàng, tác vụ Idle, đánh thức theo tick và yêu cầu chuyển tác vụ khi cần | B có ưu tiên cao được chạy khi đến hạn trên lõi hợp lệ | Bộ lập lịch FreeRTOS của IDF |
| 6. Chờ sự kiện | Queue, semaphore, danh sách chờ, timeout và xử lý khi tác vụ bị xóa | B ngủ khi chưa có dữ liệu, thức khi nhận sự kiện hoặc hết hạn | `queue.c`, `list.c` và `tasks.c` |
| 7. Quản lý bộ nhớ | Chọn vùng cấp phát, ghi nhận chủ sở hữu, xử lý thiếu bộ nhớ, hoàn trả và thống kê | Có thể từ chối A dù heap còn chỗ, xác định được lý do | Backend của IDF và phần mở rộng trong [kernel/](../kernel/) |
| 8. Đa lõi và kiểm thử | Bảo vệ cấu trúc dùng chung, tránh đánh thức bị mất, kiểm tra liên lõi | Một lõi trả bộ nhớ trong lúc lõi kia chờ mà không bị treo | `xKernelLock` và [kiểm thử liên lõi](../main/kernel_domain_tests.c) |

Có thể bắt đầu với lập lịch hợp tác, nơi tác vụ tự nhường CPU, rồi mới bổ sung ngắt định thời và lập lịch có quyền thu hồi CPU. Khi học trên hai lõi, trước hết phải hiểu dữ liệu nào chỉ một lõi sở hữu và dữ liệu nào cần khóa chung.

## 3. Từ lúc nhấn EN đến khi chạy app_main

```mermaid
flowchart TD
    A["Reset ESP32-S3"] --> B["ROM kiểm tra chế độ khởi động"]
    B -->|Chế độ tải| C["Nhận firmware qua công cụ nạp"]
    B -->|Khởi động từ flash| D["Bootloader cấp hai"]
    D --> E["Đọc bảng phân vùng và chọn ứng dụng"]
    E --> F["Nạp các đoạn RAM và ánh xạ mã, dữ liệu trong flash"]
    F --> G["Startup của ESP-IDF và khởi tạo hai lõi"]
    G --> H["Tạo main_task và khởi động scheduler"]
    H --> I["main_task gọi app_main"]
    I --> J["Kiểm tra kernel rồi chạy tải ảnh và cảm biến"]
```

Trong cấu hình được đo, bootloader nằm tại `0x0`, bảng phân vùng tại `0x8000` và ảnh ứng dụng tại `0x10000`. Đó là **offset trong flash**, không phải địa chỉ mà CPU nhất thiết dùng để thực thi từng hàm. Tệp `flash_args` cho biết nơi ghi ảnh. Tệp `os-btl.map` cho biết địa chỉ và cách liên kết các symbol.

Có thể tự lần theo chuỗi gọi trong [mã startup của IDF](https://github.com/espressif/esp-idf/blob/fff9895c82d744c7237be8847347bdd1b07c6643/components/esp_system/startup.c) và [app_startup.c](https://github.com/espressif/esp-idf/blob/fff9895c82d744c7237be8847347bdd1b07c6643/components/freertos/app_startup.c). Hàm `esp_startup_start_app` tạo `main_task` rồi gọi `vTaskStartScheduler`. Khi scheduler chạy `main_task`, tác vụ này gọi [app_main](../main/main.c). Vì vậy chương trình có thể gọi API FreeRTOS ngay trong `app_main`. Khi hàm trả về, `main_task` tự xóa. Dòng `Returned from app_main()` sau `END,PASS` là kết thúc bình thường.

## 4. Một tác vụ được lưu và lập lịch thế nào?

**TCB** là cấu trúc kernel lưu thông tin để quản lý một tác vụ. **Stack** chứa ngữ cảnh gọi hàm và dữ liệu tự động khi tác vụ thực thi. Trong quá trình chuyển ngữ cảnh, port CPU lưu các thanh ghi cần thiết và giữ thông tin để tìm lại stack. Mỗi TCB còn gắn với độ ưu tiên, ràng buộc lõi và các phần tử danh sách. Không lưu cả ảnh 512 KiB trong TCB.

| Trạng thái | Ý nghĩa | Ví dụ cụ thể |
|---|---|---|
| Running | Đang thực thi trên một lõi | Consumer đang tính Sobel |
| Ready | Có thể chạy khi được cấp CPU | B vừa được đánh thức và đang chờ được chọn |
| Blocked | Chờ thời gian hoặc sự kiện | B đợi chu kỳ kế tiếp, producer đợi ngân sách |
| Suspended | Bị tạm dừng tường minh qua API | Một tác vụ thử bị tạm dừng bằng `vTaskSuspend` |

`MEMWAIT_QUOTA` là **lý do** gắn thêm cho trạng thái Blocked. Một tác vụ chờ queue cũng có thể Blocked mà không mang lý do này. Khi task trở về Ready, bản vá xóa cờ chờ. Thức dậy chỉ cho tác vụ cơ hội thử lại. CPU có thể đang bận và ngân sách có thể đã được tác vụ khác dùng.

Ở cấu hình này, mỗi tick danh nghĩa dài 1 ms. Trên lõi 1, B ưu tiên 6 và Sobel ưu tiên 4. Khi B sẵn sàng, scheduler có thể tạm ngưng Sobel để cho B chạy. Khi B chờ kỳ tiếp theo bằng `vTaskDelayUntil`, Sobel tiếp tục. Lõi 0 có thể đồng thời tạo ảnh. Thứ tự chạy còn phụ thuộc ràng buộc lõi, ngắt và khoảng thời gian kernel chưa thể chuyển ngữ cảnh. Một tick 1 ms không bảo đảm mọi phản hồi đều trong 1 ms.

**ISR** là hàm xử lý ngắt. ISR cần hoàn tất nhanh và dùng API hỗ trợ ngữ cảnh ngắt khi cần báo cho task. Thực hiện việc có thể chờ trong task. Đồ án từ chối đường chờ có timeout dương từ ISR hoặc SYSTEM. Không dùng API cấp phát của đồ án như một API `FromISR`.

## 5. Bộ nhớ nào chứa cái gì?

| Vùng | Đặc tính cần nhớ | Dữ liệu trong bài |
|---|---|---|
| Flash 16 MiB | Giữ nội dung khi mất điện | Bootloader, bảng phân vùng, firmware |
| SRAM nội | Có nhiều vùng và ràng buộc truy cập. Một phần dành cho hệ thống | TCB, stack task của demo, queue, ba dòng Sobel, pool của B |
| PSRAM 8 MiB | Bộ nhớ ngoài có cache, cần cấu hình và capability phù hợp | Khung ảnh lớn và vùng lưu mẫu benchmark tạm thời |

Heap là vùng do bộ cấp phát quản lý. Có thể có nhiều heap vật lý với khả năng truy cập khác nhau. **Miền** lại trả lời câu hỏi ai chịu chi phí. A có thể dùng cả SRAM và PSRAM. Nếu đặt hai miền cùng trần 7,5 MiB trên PSRAM 8 MiB thì tổng hai trần vượt dung lượng vật lý. Đây là hai giới hạn sử dụng, không phải hai vùng 7,5 MiB đã dành sẵn.

Khi gặp `NULL`, hãy phân biệt ba nguyên nhân sau để chọn đúng cách xử lý.

- **Hết ngân sách.** A đã sử dụng 2 MiB trên trần mềm 2 MiB và muốn thêm 512 KiB. Với API chờ, A có thể ngủ để đợi consumer trả bộ nhớ.
- **Thiếu khối liên tục.** Tổng phần trống có thể còn 700 KiB, nhưng nếu khối phù hợp lớn nhất chỉ 400 KiB thì một ảnh 512 KiB không đặt vừa. Ví dụ này minh họa phân mảnh, chưa phải kết quả đo W3.
- **Hết bản ghi kế toán.** Miền đã dùng hết phần bản ghi của mình trong 192 slot (A 144, B 48). Vẫn có thể còn RAM vật lý. Lỗi này và lỗi backend có bộ đếm riêng trong `MemBankStats`.

## 6. Vì sao phải thay đổi scheduler và heap cùng lúc?

Giả sử lõi 0 đọc thấy ngân sách đầy, định đưa producer vào danh sách chờ. Đúng lúc đó lõi 1 trả một khung, thấy danh sách rỗng nên không gọi đánh thức. Nếu lõi 0 đăng ký chờ sau đó, producer có thể ngủ tới timeout dù đã đủ chỗ. Lỗi này gọi là **mất đánh thức**.

Bản triển khai giữ chung khóa kernel cho bước kiểm tra và đăng ký chờ. Tác vụ đang chờ hữu hạn có phần tử trong danh sách sự kiện và trong cơ chế theo dõi hạn của kernel. Khi trả bộ nhớ, các tác vụ cùng miền và loại RAM được đánh thức để xét lại. Khi hết thời hạn, đường xử lý tick có thể đưa task về Ready. Xóa task đang chờ cũng phải loại bỏ liên kết khỏi danh sách. Hai lõi cần cơ chế đồng bộ chung vì chỉ ngăn lịch chạy trên một lõi chưa ngăn lõi kia sửa dữ liệu.

**Giới hạn của giải pháp.** Tăng độ ưu tiên của B chỉ ảnh hưởng quyền chạy CPU. Nếu không có bộ đệm phù hợp thì B vẫn có thể thất bại. Pool nhỏ dành cho B giải quyết một phần nhu cầu đó. Ngược lại, pool không bảo đảm B sẽ được cấp CPU đúng hạn. Cần đo cả hai loại tài nguyên.

## 7. Tự kiểm tra sau khi đọc

1. Tìm `xTaskCreatePinnedToCore`, `vTaskStartScheduler` và `app_main()` trong `app_startup.c`. Giải thích vì sao không gọi lại scheduler từ ứng dụng.
2. Mở [log M5](../results/kernel-M5.txt), tìm `MEMTOP` và `FRAME,processed=1`. Phân biệt tác vụ thử trước demo và producer chạy trong demo.
3. Đổi yêu cầu trong ví dụ từ 512 KiB sang 8 MiB. M5 sẽ từ chối vì yêu cầu vượt trần cứng 7,5 MiB. Đợi một khung khác được trả cũng không thể thỏa điều kiện đó.
4. Đọc [bài triển khai](02-trien-khai-kernel.md) và tìm hai điểm quyết định khác nhau trong code, một điểm về ngân sách và một điểm gọi backend.

## Nguồn đối chiếu

- [Luồng khởi động ESP32-S3 của Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/startup.html) giải thích ROM, bootloader và mã startup.
- [FreeRTOS của ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/freertos_idf.html) trình bày affinity, lập lịch và đồng bộ đa lõi.
- [Heap theo capability](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/mem_alloc.html) và [RAM ngoài](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/external-ram.html) giải thích điều kiện sử dụng từng vùng.
- Các liên kết `stable` có thể thay đổi theo bản phát hành. Để kiểm tra mã chính xác, dùng [cây FreeRTOS đúng commit của dự án](https://github.com/espressif/esp-idf/tree/fff9895c82d744c7237be8847347bdd1b07c6643/components/freertos) và [bản vá trong repo](../kernel/prepare.py).
