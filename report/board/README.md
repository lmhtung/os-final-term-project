# Báo cáo đo trên ESP32-S3 N16R8

Bản PDF của loạt này là [main-1-M6.pdf](../main-1-M6.pdf). Thư mục hiện tại chứa mã LaTeX độc lập, hình và bảng đã tổng hợp. Chạy `latexmk -xelatex main.tex` hoặc `tectonic main.tex` trong thư mục này. Trên Windows, bản PDF dùng Times New Roman, Arial và Consolas.

## Dữ liệu

- [70 lượt đo](../../results/board-01/measurements.csv) gồm 5 vòng, mỗi vòng xáo trộn 7 cấu hình và 2 tải theo hạt giống 20261219. Mỗi lượt có tệp UART và tệp văn bản. Cùng một bo, cùng phiên bản nhân, cùng mã băm nguồn kernel và main. Một số firmware đã được build trước loạt đo và được xác nhận lại bằng mã băm.
- [Đánh giá 13 tiêu chí](../../results/board-01/VERDICT.md) tách tính hợp lệ của lượt đo khỏi hành vi và chi phí.
- [Ca kiểm thử bổ sung](../../results/board-tests/README.md) gồm T26 100.000 vòng, 16 bản M6 cài lỗi, đối chứng và điểm giám sát phần cứng. Nhật ký khôi phục M5 được lưu riêng.
- Ảnh được tạo bằng phần mềm. Hai lõi, RAM, cảm biến nhiệt trong chip và bộ lọc Sobel chạy trên bo thật. Không dùng camera vật lý. Không gộp 5 cặp đo M5–M6 trước đây vào 70 lượt này.

## Kiểm tra lại

Từ thư mục gốc của dự án hoặc gói dữ liệu đã giải nén, dùng Python 3.10 trở lên.

```powershell
python tools/campaign.py results/board-01
python tools/stats_runs.py "results/board-01/ext-*.txt"
python tools/stats_runs.py "results/board-01/w2-*.txt"
python report/board/measurements.py
```

Lệnh cuối cần ReportLab và phông Times New Roman. Có thể đặt biến REPORT_FONTS tới thư mục chứa times.ttf và timesbd.ttf. Chương trình kiểm tra mã băm UART, bản ghi, nhãn cảm biến và cấu hình trước khi tạo bốn hình và các bảng. Số liệu trong lời văn mô tả riêng loạt đo này.

Gói dữ liệu dùng để kiểm tra kết quả và biên dịch báo cáo. Để đo loạt mới, dùng toàn bộ repo có mã nguồn firmware và môi trường ESP-IDF v6.1. Lệnh trong phần phụ lục dùng thư mục mới để giữ nguyên nhật ký đã công bố.
