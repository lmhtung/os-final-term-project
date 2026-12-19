# Ghi chú thuyết trình (khớp với `ThuyetTrinh.pdf`, 31 trang)

Mục tiêu: **khoảng 17 phút** cho 28 trang đầu, trong đó 2 phút trình diễn. Trang 29–31 là slide dự phòng cho phần hỏi đáp.
Cột "giây" là thời gian gợi ý. Trang mở phần (4, 7, 11, 16, 19, 25) chỉ lật qua.

**Lộ trình 12 phút:** bỏ trang 9, 18 và 22; ở trang 10, 12 và 15 chỉ đọc dòng thông điệp in đậm; trình diễn bằng ảnh log ở trang 26, không nạp bo.

**Một câu để nhớ:** độ ưu tiên cho tác vụ CPU, nhưng không cho nó bộ nhớ; nhóm sửa nhân FreeRTOS để cho cả hai.

| Trang | Nội dung | Giây | Ý chính cần nói |
|---|---|---|---|
| 1–2 | Bìa | 20 | Tên đề tài, nhóm, giảng viên hướng dẫn. |
| 3 | Nội dung | 20 | Hai phần trọng tâm là III (can thiệp vào nhân) và V (kết quả). |
| 5 | Vấn đề | 60 | B ưu tiên cao nhất, luôn được chạy đúng giờ, nhưng xin bộ nhớ thì nhận NULL. Bộ lập lịch không sai; nó không quản lý bộ nhớ. |
| 6 | Phiên bản đầu | 45 | `ah_alloc` ở tầng ứng dụng không thấy `xQueueCreate`. Nói thẳng: từng ý tưởng đã có ở Tock, Zephyr, ThreadX, Linux; phần của nhóm là đưa vào FreeRTOS hai lõi và đo từng phần. |
| 8 | Kiến trúc | 50 | Ứng dụng gọi API như cũ. Ba khối đỏ là phần mới, nằm trong nhân. |
| 9 | Ngân sách | 50 | Đọc công thức; nhấn mạnh P: hai lõi cùng hỏi một lúc thì không được cùng thấy "còn chỗ". SYSTEM không có trần, nên cần vùng dự trữ. |
| 10 | Bảy cấu hình | 35 | Mỗi cấu hình thêm một cơ chế, nên biết kết quả đến từ đâu. Cốt lõi: M2, M3, M4. |
| 12 | Sửa ở đâu | 45 | 11 tệp, +749/−26. Ba trường mới trong TCB. |
| 13 | Đường đi của `xQueueCreate` | 50 | Giữ khóa để giữ chỗ, nhả khóa để cấp phát, giữ khóa lại để ghi sổ. |
| 14 | Chờ trong bộ lập lịch | 70 | **Trang quan trọng nhất.** Nói hình trái trước (ngủ dù bộ nhớ đã có), rồi hình phải. Dẫn số: 800.000 vòng, 0 lần mất đánh thức. |
| 15 | Dự trữ, trần, ưu tiên | 50 | M4 là mảng tĩnh nên SYSTEM không lấy được. M6 nâng cả miền vì không biết ai sắp trả. |
| 17 | Kiểm chứng | 50 | Cố ý làm hỏng nhân 16 kiểu, bắt đủ 16. Nói luôn: lần đầu có 2 lỗi lọt qua, phải viết lại ca kiểm thử. |
| 18 | Bằng chứng | 45 | Tắt tính năng thì mã máy trùng khít. QEMU chỉ nói đúng hay sai; thời gian lấy từ bo. |
| 20 | RQ1, RQ2 | 60 | Đọc bảng theo cột: A chiếm thì M2 cứu được; SYSTEM chiếm thì phải tới M4. Cột đối chứng loại trừ nguyên nhân CPU. |
| 21 | RQ3 | 45 | Từ M3 không mất ảnh nào. Cái giá là A phải chờ. |
| 22 | Trên bo | 40 | 17 thành 96 ảnh. Nói rõ: số đo của phiên bản nhân trước phần mở rộng, một lượt mỗi cấu hình. |
| 23 | RQ4 | 50 | M6 cắt thời gian chờ từ 312–313 xuống 12–13 tick. M5 chưa cho lợi ích đo được: nói thẳng, đừng bào chữa. |
| 24 | RQ5 | 40 | Khoảng 5 µs mỗi cặp cấp và trả; gần hết chi phí là việc ghi sổ. |
| 26 | Trình diễn | 120 | Nạp sẵn M5 trước giờ báo cáo. Gõ `m` lúc đang xử lý ảnh, chỉ vào dòng `MEMWAIT_QUOTA`. Bo trục trặc thì dùng log trên slide. |
| 27 | Kết luận | 50 | Giới hạn, chờ và dự trữ là phần đáng giá. Nêu hạn chế trước khi bị hỏi. |
| 28 | Cảm ơn | 10 | Mời đặt câu hỏi. |

## Câu hỏi dễ gặp

| Câu hỏi | Trả lời ngắn | Slide |
|---|---|---|
| Phần nào thật sự là nhân? | TCB, `pvPortMalloc`, danh sách chờ của bộ lập lịch, tính ưu tiên. Bật lên thì 4/4 tệp C của FreeRTOS đổi mã máy. | 12, 18 |
| Sao không dùng semaphore đếm bộ nhớ? | Semaphore chỉ đếm những chỗ ứng dụng nhớ gọi. Nó không thấy `xQueueCreate`, và kiểm tra rồi mới chờ dễ mất đánh thức. | 6, 14 |
| Khác gì `heap_caps` của ESP-IDF? | `heap_caps` chọn loại bộ nhớ, không giới hạn theo nhóm tác vụ và không cho chờ. | 8 |
| B có thất bại khi chạy bình thường không? | Không, kể cả ở M0. B chỉ thất bại khi có tác vụ chiếm hết SRAM (tải HOARD). | 20, 22 |
| Vậy M5 để làm gì? | Hiện chưa chứng minh được lợi ích. Nhóm giữ lại vì nó chạy đúng và nêu rõ là hướng cần tìm tải phù hợp. | 23 |
| Đã chạy trên bo chưa? | Bản trước phần mở rộng: rồi, một lượt mỗi cấu hình. Bản hiện tại: mới chạy trên QEMU. | 18, 22 |
| Có ngăn A ghi đè bộ nhớ của B không? | Không. Đề tài giới hạn lượng, không cách ly địa chỉ. | 31 |
| Có thể bế tắc không? | Có thể mọi tác vụ của một miền cùng chờ; nhân đếm được, và mọi lần chờ đều có giới hạn thời gian. | 31 |

**Khi có số đo mới trên bo:** cập nhật trang 18, 22, 23 (hình trái), 24 và 27, rồi sửa lại các dòng tương ứng ở bảng trên.
