# M5 và M6 trên ESP32-S3 N16R8

[Báo cáo có kết quả M6](../../report/main-1-M6.pdf) · [Phụ lục 2 trang](M6-thuc-nghiem.pdf) · [Đoạn LaTeX cho mục VI.5](RQ4-M6.tex) · [CSV từng lượt](ket-qua.csv) · [Thống kê](thong-ke.md)

Trong bài INVERSION, tác vụ L giữ hết ngân sách PSRAM của miền A. H cần 1 KiB trong cùng miền. Tác vụ trung gian M thuộc SYSTEM chiếm CPU 300 tick trên lõi 1. M6 nâng tạm thời ưu tiên của L từ 2 lên 6, giúp L trả bộ nhớ sớm. Sau đó L trở về mức 2.

| Chỉ số | M5 | M6 |
|---|---:|---:|
| Thời gian H chờ trong mỗi lượt | 338 ms | 38 ms |
| H nhận bộ nhớ trước khi M kết thúc | 0/5 | 5/5 |
| Ảnh xử lý xong | 480/480 | 480/480 |
| Mẫu nhiệt độ đúng hạn | 6.125/6.125 | 6.125/6.125 |

Mức giảm 88,76% chỉ áp dụng cho thời gian chờ trong kịch bản này. Tốc độ Sobel của cả hai bản là 7,84 ảnh/giây. Đây là 5 cặp đo mở rộng trên một bo, chưa đủ để chấm toàn bộ tiêu chí của loạt 70 lượt.

## Đối chiếu

Mỗi cặp lẻ chạy M6 trước, mỗi cặp chẵn chạy M5 trước. Mỗi lượt bắt đầu bằng một lần đặt lại bo. Tên tệp ext-M6-01 ứng với lần đo M6 trong cặp đầu tiên. Tệp .uart giữ nguyên byte từ UART, tệp .txt chứa các bản ghi thử nghiệm. Hai tệp demo-M5-restore xác nhận đã khôi phục firmware sau phép đo và được loại khỏi thống kê.

[Manifest](manifest.json) lưu thứ tự, mã băm firmware, mã nguồn, cấu hình và từng log. Mã nguồn khi đo là 1f5814e có thay đổi cục bộ. Trường source nhận diện nội dung kernel/ và main/ theo hàm source_digest trong tools/campaign.py. Manifest này dành riêng cho 5 cặp đo, không dùng để tiếp tục một campaign.

Chạy tại thư mục gốc của repo để tính lại bảng thống kê từ 10 tệp kết quả.

```sh
python tools/stats_runs.py "results/M6-UART/ext-*.txt"
```

Để kiểm tra một lượt, chọn đúng bộ kiểm thử mở rộng và nguồn dữ liệu trên bo.

```sh
python tools/check_run.py --target board --suite ext results/M6-UART/ext-M6-01.txt
```

Hình 5 trong [báo cáo M6](../../report/main-1-M6.pdf) dùng 5 cặp đo trên ESP32-S3 từ 10 tệp `ext-*.txt` trong thư mục này. Chương VI trình bày kết quả và chi phí của M6. Phụ lục hai trang được lưu riêng. Biên dịch `report/main.tex` sẽ tạo báo cáo gốc với Hình 5 dùng dữ liệu QEMU.
