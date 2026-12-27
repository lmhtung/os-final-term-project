# Ghi chú thuyết trình (khớp với `ThuyetTrinh.pdf`, 23 trang nội dung)

Số trang dưới đây là số in ở góc phải slide. Bìa, trang chuyển phần và trang cảm ơn không đánh số.
Tổng thời gian gợi ý: **khoảng 19 phút**.

**Bản khoảng 14 phút:** bỏ trang 6, 11, 13, 14, 19, 20 và 22 (vùng dự trữ và kế thừa ưu tiên khi đó chỉ nhắc ở trang 8 và 23).

**Mạch chính:** chip làm nhiều việc → kernel chia CPU rất tốt nhưng chia bộ nhớ thì không → ta sửa trong kernel → đo xem từng cơ chế giúp được gì.

| Trang | Giây | Ý cần nói |
|---|---|---|
| **Phần I** | | |
| 1 · Bối cảnh | 45 | Ba tác vụ trên một chip hai lõi. Hai tác vụ ảnh tốn nhiều bộ nhớ; tác vụ nhiệt độ cần rất ít nhưng không được lỡ. SRAM chỉ còn khoảng 370 KiB. |
| 2 · Kernel là gì | 70 | Đi từ trên xuống: ứng dụng gọi API; bên trong kernel có bốn khối; lớp cổng làm việc với chip; dưới cùng là phần cứng. Chỉ vào khối viền đỏ: đây là chỗ đề tài mở rộng. |
| 3 · Chia CPU | 55 | Ba trạng thái Ready, Running, Blocked (bỏ qua Suspended). Mỗi lõi chọn tác vụ sẵn sàng có ưu tiên cao nhất mà nó được phép chạy. Nhấn: thiếu thì ngủ, có thì được đánh thức. |
| 4 · Chia bộ nhớ | 50 | Cùng một kernel, nhưng `pvPortMalloc` không hỏi ai đang xin. So hai cột CPU và bộ nhớ trong bảng. |
| 5 · Hậu quả | 45 | B được chạy đúng giờ, bộ lập lịch không sai, nhưng xin bộ nhớ thì nhận NULL. Số 150/150 là phép thử cố ý chiếm hết SRAM, không phải tải bình thường. |
| 6 · Hệ khác | 35 | Nói thẳng: ý tưởng không mới. Phần của nhóm là đưa vào FreeRTOS hai lõi, giữ API và đo riêng từng cơ chế. |
| **Phần II** | | |
| 7 · Tác động tầng nào | 60 | **Trang quan trọng.** Cùng mô hình trang 2, giờ tô màu theo mức tác động. Ba chỗ trong kernel: TCB, bộ lập lịch, cổng cấp phát. Bộ quản lý miền nằm bên cạnh và nối cả ba. |
| 8 · Miền | 50 | A, B, SYSTEM. Vạch đậm là trần. SYSTEM không có trần vì kernel không được tự chặn mình, nên B cần vùng dự trữ. |
| 9 · Bài toán | 60 | Đọc hình ngân sách trước, rồi hai mục tiêu, rồi bất đẳng thức. Chỗ khó là hai lõi làm cùng lúc. |
| **Phần III** | | |
| 10 · Đường đi | 60 | Đi theo số 1 đến 5. Ô xám chạy ngoài khóa vì heap có khóa riêng và có thể lâu. P giữ chỗ trong khoảng đó. API cũ có thời gian chờ bằng 0 nên đi thẳng xuống NULL. |
| 11 · Ghi sổ | 45 | Người tạo, người dùng, người trả là ba tác vụ khác nhau. Phí gắn với khối nên vẫn về đúng A. |
| 12 · Chờ | 70 | **Phần khó nhất.** Kể hình trái theo thứ tự từ trên xuống, rồi hình phải. Trong 400.000 vòng trên bo, 73% số vòng tác vụ phải ngủ thật. |
| 13 · Dự trữ, trần | 45 | Dự trữ là mảng tĩnh nên không ai lấy được. Giới hạn: tối đa 16 khối, mỗi khối 256 byte. Trần thích nghi chỉ là con số kế toán; A trả hết thì trần về 2 MiB. |
| 14 · Kế thừa ưu tiên | 55 | Hình trái: H đợi L, L đợi M. Hình phải: L mượn ưu tiên nên chạy trước M. Khác mutex ở chỗ không biết ai sắp trả. |
| 15 · Bảy cấu hình | 40 | Mỗi cấu hình cộng thêm một cơ chế, nên biết kết quả đến từ đâu. QEMU để kiểm tra đúng sai, bo để lấy số liệu. Nói luôn: 13 tiêu chí chốt trước khi đo, 12 đạt, 1 không đạt (trang 18). |
| **Phần IV** | | |
| 16 · Đáng tin không | 45 | Nói luôn chuyện 2 lỗi lọt qua lần đầu (bỏ qua P, và nhả khóa trước khi chờ). |
| 17 · B có bị từ chối | 50 | Đọc theo cột. Cột trái đổi ở M2, cột phải đổi ở M4. |
| 18 · Chờ được gì | 45 | Từ 17 lên 95–96 ảnh. **Nói thẳng tiêu chí không đạt:** M3, M4 mất 1 ảnh mỗi lượt vì một lần chờ quá 200 ms. Chờ có hạn chỉ giảm mất ảnh, không loại bỏ. |
| 19 · Trần thích nghi | 40 | Nói thẳng là lợi ích chưa rõ: hơn một ảnh ở tải này, chờ lâu hơn ở tải kia. Đừng nói M5 "tốt hơn". |
| 20 · Kế thừa ưu tiên | 35 | 338 xuống 38 ms. M chiếm CPU 300 ms, đúng bằng phần giảm được. |
| 21 · Chi phí | 40 | Nhỏ với tải ảnh; đáng kể nếu cấp phát hàng chục nghìn lần mỗi giây. |
| 22 · Nhìn vào kernel | 40 | Có bo thì gõ `m` trong lúc đang tải ảnh; không thì đọc log trên slide. |
| **Phần V** | | |
| 23 · Kết luận | 50 | Đọc theo hàng. Nêu hạn chế trước khi bị hỏi. |

## Câu hỏi dễ gặp

| Câu hỏi | Trả lời ngắn | Trang |
|---|---|---|
| Phần nào thật sự là kernel? | TCB, `pvPortMalloc`, danh sách chờ của bộ lập lịch, tính ưu tiên. Bật lên thì cả 4 tệp C bị sửa của FreeRTOS đổi mã máy. | 7, 16 |
| Sao không dùng semaphore đếm bộ nhớ? | Semaphore chỉ đếm những chỗ ứng dụng nhớ gọi. Nó không thấy bộ nhớ mà `xQueueCreate` xin. | 4, 10 |
| Khác gì `heap_caps` của ESP-IDF? | `heap_caps` chọn loại bộ nhớ, không giới hạn theo nhóm tác vụ và không cho chờ. | 7 |
| `xQueueCreate` giờ có chờ không? | Không, vẫn trả NULL ngay. Chỉ `pvMemDomainAlloc` có tham số chờ. | 10 |
| `malloc` có bị tính phí không? | Không, nó đi thẳng xuống heap. Công cụ kiểm toán liệt kê 19 hàm như vậy trong firmware M5. | 10 |
| Sao đánh thức tất cả tác vụ đang chờ? | Đánh thức một có thể trúng tác vụ xin khối quá lớn. Đánh thức hết theo ưu tiên, mỗi tác vụ tự kiểm tra lại. | 12 |
| Có thể bế tắc không? | Mọi tác vụ của một miền có thể cùng chờ. Kernel đếm được, và chờ vô hạn bị cấm nên hết giờ luôn gỡ được. | 12 |
| Có ngăn A ghi đè bộ nhớ của B không? | Không. Đề tài giới hạn lượng, không cách ly địa chỉ. | 23 |
| B có hỏng khi chạy bình thường không? | Không, kể cả ở M0, vì tải ảnh chừa lại SRAM. B chỉ hỏng khi có tác vụ chiếm hết SRAM. | 5, 17 |
| Vậy M5 để làm gì? | Chạy đúng, nhưng chỉ hơn M4 một ảnh ở một tải và chờ lâu hơn ở tải kia. Cần tải mà miền khác thiếu đúng phần PSRAM A chưa dùng. | 19 |
| Đã chạy trên bo chưa? | Rồi. 70 lượt với bản hiện tại: 7 cấu hình, 2 tải, 5 lượt mỗi tổ hợp. Log ở `results/board-01/`. | 15 |
| Sao M3, M4 mất đúng một ảnh? | A chỉ chờ tối đa 200 ms mỗi lần xin, và có một lần vượt hạn trong khoảng ảnh 8–16, khi bên lọc ảnh chậm hơn khoảng 100 ms. Nhóm chưa tìm ra vì sao đoạn đó chậm. | 18 |
| Năm lượt giống hệt nhau, có đáng ngờ không? | Tải và ảnh được sinh theo cách xác định trên chip, nên lặp lại gần như từng mili giây. Vì vậy nhóm không coi đó là năm quan sát độc lập. | 18, 19 |

**Khi có loạt đo mới:** sửa tên thư mục `board-01` trong `report/make_figures.py` và `slides/make_figures.py`, chạy cả hai, rồi cập nhật trang 15–23.
