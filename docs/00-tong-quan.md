# 00 · Đọc trước — Từ kernel đến bài toán của nhóm

**Kernel (nhân hệ điều hành) là phần mềm điều phối việc sử dụng CPU, bộ nhớ và các tài nguyên khác.** Đồ án của nhóm tập trung vào một câu hỏi. Khi một công việc cần thêm RAM, lúc nào nên cấp ngay, lúc nào nên cho chờ và cần giữ lại gì cho công việc khác?

## 1. Một kernel cần làm được những gì?

Hãy bắt đầu với một bo chỉ làm một việc. CPU có thể chạy một vòng lặp đọc nhiệt độ rồi in kết quả. Bây giờ thêm việc xử lý ảnh. Nếu chương trình phải lọc xong cả ảnh mới quay lại đọc nhiệt độ, nó có thể bỏ lỡ lần đo tiếp theo.

Ta có thể chia chương trình thành nhiều **tác vụ**. Mỗi tác vụ là một công việc có thể tạm dừng rồi chạy tiếp. Với một hệ điều hành thời gian thực như FreeRTOS, có năm câu hỏi cơ bản cần giải quyết.

| Câu hỏi | Việc kernel cần làm |
|---|---|
| Đang làm đến đâu? | Lưu trạng thái của từng tác vụ để tiếp tục đúng chỗ khi được chạy lại. |
| Ai được chạy bây giờ? | Chọn tác vụ sẵn sàng theo độ ưu tiên và lõi CPU có thể chạy nó. Đây là **lập lịch**. |
| Khi nào cần chạy lại? | Theo dõi thời gian và đánh thức tác vụ khi đến kỳ hoặc khi có sự kiện. |
| Các tác vụ phối hợp ra sao? | Cho chúng chuyển dữ liệu qua hàng đợi và bảo vệ dữ liệu dùng chung. |
| Bộ nhớ lấy ở đâu và khi nào được dùng lại? | Phối hợp với bộ cấp phát để xin và trả các vùng RAM. |

Trên ESP32-S3, mã khởi động chuẩn bị phần cứng rồi khởi động FreeRTOS. Khi hàm `app_main()` của nhóm bắt đầu, kernel đã hoạt động. Nhóm dùng nền tảng đó để mở rộng cách quản lý RAM và cách tác vụ chờ RAM.

## 2. Bài của nhóm cần gì?

Bo chạy ba tác vụ, chia thành hai nhóm để quản lý bộ nhớ. Trong tài liệu kỹ thuật, mỗi nhóm được gọi là một **miền**.

| Nhóm | Công việc | Cần bộ nhớ để làm gì? |
|---|---|---|
| A · Ảnh | Một tác vụ tạo ảnh thử, một tác vụ tìm đường biên trong ảnh rồi trả bộ nhớ. | Giữ các ảnh lớn trong **PSRAM** (RAM ngoài) và vài dòng đang xử lý trong **SRAM** (RAM nội). |
| B · Nhiệt độ | Một tác vụ đọc nhiệt độ chip mỗi 10 mili giây. | Dùng một lượng nhỏ SRAM để tạo hàng đợi và gói dữ liệu. |

**Vấn đề xuất hiện khi A tạo ảnh nhanh hơn tốc độ xử lý.** Ảnh mới đến trong lúc ảnh cũ vẫn đang được dùng. A cần thêm chỗ, dù từng ảnh đều được giải phóng sau khi xử lý xong.

Trong demo, A còn tạo nhiều hàng đợi trong SRAM để gây áp lực lên cùng loại RAM mà B cần. Chi tiết này giải thích vì sao bài thử có cả hai loại bộ nhớ. Ảnh lấp đầy PSRAM tự nó chưa đủ để kết luận B sẽ thiếu SRAM.

## 3. FreeRTOS đã làm gì và nhóm bổ sung gì?

FreeRTOS đã biết cho B chạy trước khi B có độ ưu tiên cao hơn và đến kỳ đo. Nhưng **được chạy trước không đảm bảo có RAM để dùng**. Bộ cấp phát cũng cần biết công việc nào phải được dành sẵn bộ nhớ. Đây là yêu cầu do ứng dụng của nhóm đặt ra.

Nhóm bổ sung bốn quy tắc vào kernel.

1. **Ghi nhận và giới hạn.** Khi cấp một khối, ghi nhớ nhóm nào đang giữ bao nhiêu RAM. Khi trả, hoàn lại đúng ngân sách của nhóm đó.
2. **Cho phép chờ.** Nếu tác vụ tạo ảnh chạm hạn mức, nó có thể tạm dừng để tác vụ lọc ảnh xử lý xong và trả bộ nhớ. Yêu cầu tạo hàng đợi thông thường vẫn trả lỗi ngay khi vượt hạn mức.
3. **Dành riêng cho B.** B có 4 KiB SRAM chia thành 16 khối nhỏ. A không thể lấy các khối này qua bộ cấp phát của nhóm.
4. **Điều chỉnh theo tải.** Hạn mức PSRAM của A có thể tăng khi A phải chờ và giảm khi nhu cầu hạ xuống. Đây là phần **Adaptive**, nghĩa là thích nghi.

## 4. Theo dõi một ảnh từ lúc xin RAM đến lúc được xử lý

Hãy xét cấu hình trình diễn M5. Mỗi ảnh chiếm **0,5 MiB**. A bắt đầu với hạn mức **2 MiB**, vừa đủ giữ bốn ảnh. Giả sử chưa ảnh nào được trả và PSRAM vật lý vẫn còn chỗ.

| Diễn biến | A đang giữ | Hạn mức của A |
|---|---:|---:|
| A đã tạo bốn ảnh | 2 MiB | 2 MiB |
| A xin chỗ cho ảnh thứ năm và phải chờ | 2 MiB | 2 MiB |
| Tác vụ lọc xử lý xong một ảnh và trả bộ nhớ | 1,5 MiB | 2 MiB |
| A được chạy lại, hạn mức tăng một bước và ảnh thứ năm được cấp | 2 MiB | 2,5 MiB |
| Nếu A xin thêm ảnh thứ sáu ngay, lần này còn đủ ngân sách | 2,5 MiB | 2,5 MiB |

**Vì sao cần tăng hạn mức nếu vừa trả xong một ảnh?** Việc trả bộ nhớ đã đủ giúp ảnh thứ năm có chỗ. Việc tăng hạn mức giúp ảnh thứ sáu có thể được cấp ngay. Đó là khác biệt giữa **chờ** và **thích nghi**.

Trong thời gian tác vụ tạo ảnh chờ, tác vụ lọc ảnh và tác vụ đo nhiệt độ vẫn có thể chạy. Khi tải giảm, hạn mức hạ dần. Khi A trả hết ảnh, hạn mức về 2 MiB. Con số này là mức được phép dùng, nên lúc đó A có thể đang giữ **0 byte**.

## 5. Nhìn vào kết quả, ta kết luận được gì?

Nhóm đã đo sáu cấu hình M0–M5 trên bo thật [trước khi mở rộng kernel](../BUILD_VERIFICATION.md). Hãy đọc ba mốc này trước.

| Cấu hình | Kết quả một lượt | Điều cần nhớ |
|---|---|---|
| [M0 · Cấp phát mặc định](../results/kernel-M0.txt) | 17/96 ảnh | Trong bản này, ứng dụng bỏ yêu cầu khi không xin được bộ đệm. |
| [M3 · Có thể chờ](../results/kernel-M3.txt) | 96/96 ảnh | Chờ bộ nhớ được trả đã đủ để hoàn thành toàn bộ ảnh trong lượt thử. |
| [M5 · Có dự trữ và thích nghi](../results/kernel-M5.txt) | 96/96 ảnh | Hạn mức của A tăng từ 2 lên 7,5 MiB rồi trở về 2 MiB. |

Muốn xem riêng tác dụng của Adaptive, hãy so với [M4](../results/kernel-M4.txt). Cả hai đều có cơ chế chờ và vùng dự trữ cho B. Ở khung thứ 8, M4 đang giữ 7,5 MiB còn M5 giữ 5,5 MiB. Về sau cả hai cùng đạt đỉnh 7,5 MiB. Cả sáu cấu hình đều đo nhiệt độ đúng hạn trong các lượt đã ghi.

**Kết luận phù hợp** là cơ chế chờ giúp tránh bỏ ảnh trong bài thử, còn Adaptive cho phép ngân sách thay đổi theo nhu cầu. Các số đo này chưa chứng minh M5 xử lý nhanh hơn hay giúp B ít trễ hạn hơn.

## 6. Nếu tác vụ có thể trả RAM lại chưa được chạy thì sao?

Giả sử một tác vụ quan trọng phải chờ tác vụ ưu tiên thấp trả bộ nhớ. Một tác vụ khác liên tục chiếm CPU, khiến tác vụ giữ bộ nhớ chưa có cơ hội chạy. Tác vụ quan trọng cũng phải đợi theo.

Đó là vấn đề **đảo ngược ưu tiên**. Cấu hình M6 thử nâng tạm thời ưu tiên của các tác vụ cùng miền đang không chờ ngân sách để chúng có cơ hội chạy và trả RAM sớm hơn. Xem [năm cặp đo M5 và M6 trên bo](../results/M6-UART/). Bảng ở mục 5 thuộc loạt đo trước khi có M6.

## 7. Muốn hiểu sâu hơn thì mở đâu?

- Muốn biết một tác vụ được dừng và chạy lại như thế nào, đọc [01 · Kernel và hệ điều hành](01-kernel-va-he-dieu-hanh.md).
- Muốn lần theo ảnh thứ năm trong code, bắt đầu ở `produce()` trong [camera_demo.c](../main/camera_demo.c), rồi xem `pvMemDomainAlloc()` trong [memdom.c](../kernel/memdom.c) và `vMemDomainBlock()` trong [memdom_tasks.inc](../kernel/memdom_tasks.inc). [Tài liệu 02](02-trien-khai-kernel.md) giải thích cách ghép các phần này vào FreeRTOS.
- Muốn quan sát trên bo và chuẩn bị thuyết trình, đọc [03 · Chạy và trình bày demo](03-demo.md).
- Muốn tìm hiểu M6 và các phép thử bổ sung, đọc [04 · Phần mở rộng kernel](04-mo-rong-kernel.md).
