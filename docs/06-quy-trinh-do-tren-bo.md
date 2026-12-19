# 06 · Quy trình đo trên bo

[Trang chính](../README.md) · [Phần mở rộng](04-mo-rong-kernel.md) · [Kiểm chứng kernel](05-kiem-chung-kernel.md)

**Trạng thái.** Quy trình và ngưỡng trong trang này được chốt ngày 2026-12-19, **trước** khi có lượt đo nào của phiên bản kernel hiện tại trên bo. Cả script lẫn ngưỡng đã chạy thử trên QEMU. Các ngưỡng hành vi được đặt sau khi đã thấy các lượt thử trên QEMU, nên loạt đo trên bo mới là phép thử thật của chúng. Phần nạp firmware và đọc UART mới được thử bằng cổng nối tiếp giả, vì máy viết script không có bo.

## 1. Chạy cả loạt bằng một lệnh

Cắm bo vào cổng UART, đóng IDF Monitor và trang web demo, mở PowerShell của ESP-IDF rồi chạy:

```powershell
python tools\campaign.py results\board-01 --port COM7
```

Lệnh này build 14 firmware (7 mode × 2 tải), kiểm tra từng bản bằng `verify_kernel.py`, rồi nạp và đo 70 lượt. Kết quả gồm một log cho mỗi lượt, `manifest.json` và `VERDICT.md`.

- **Bị ngắt giữa chừng**: chạy lại đúng lệnh đó. Script làm tiếp từ lượt còn thiếu và không build lại.
- **Một lượt hỏng**: script ghi lại lý do rồi đi tiếp. Không xóa lượt hỏng. Một lượt hỏng làm tiêu chí B0 không đạt, nên phải tìm nguyên nhân rồi đo loạt mới ở thư mục khác.
- **Xem lại phán quyết** mà không cần bo: `python tools\campaign.py results\board-01`.
- **Thử nhanh trước**: thêm `--modes 0 5 --runs 1` và dùng một thư mục khác.

### Khi chỉ có một buổi

Thử đường đo với hai lượt trước, vào một thư mục riêng:

```powershell
python tools\campaign.py results\board-thu --port COM7 --suites ext --modes 0 5 --runs 1
```

Nếu cả hai lượt đạt, đo 35 lượt của tải `ext`:

```powershell
python tools\campaign.py results\board-01 --port COM7 --suites ext
```

Loạt rút gọn này bỏ tải `w2`, nên B5, B6 và C5 sẽ ghi `NOT ENOUGH DATA`. Trong báo cáo, dùng số W2 của QEMU và ghi rõ nguồn.

## 2. Cách bố trí phép đo

| Yếu tố | Quy định | Lý do |
|---|---|---|
| Số lượt | 5 lượt cho mỗi cặp mode và tải | Mức tối thiểu để tính khoảng tin cậy trong `stats_runs.py` |
| Thứ tự | Mỗi vòng chạy đủ mọi cấu hình theo thứ tự ngẫu nhiên, seed cố định `20261219` | Bo nóng lên hay trôi theo thời gian không dồn vào một mode |
| Giữ nguyên | Cùng bo, cáp, nguồn, phiên bản IDF và mã nguồn | Chỉ mode thay đổi |
| Truy vết | `manifest.json` lưu commit, mã băm mã nguồn, mã băm từng firmware và mã băm `criteria.py` | Biết chính xác số liệu thuộc phiên bản nào |
| Thống kê | Trung bình, khoảng tin cậy 95% bằng bootstrap 10.000 lần | Giữ giao thức của báo cáo cũ |

Hai tải:

- **`ext`**: bộ kiểm thử mở rộng rồi tới đợt 96 ảnh dồn dập, A xin bộ nhớ nhanh nhất có thể.
- **`w2`**: camera phát một ảnh mỗi 200 ms trong 144 ảnh. Từ ảnh 24 đến 35, bên nhận chậm thêm 600 ms mỗi ảnh rồi trở lại bình thường.

## 3. Ngưỡng chốt trước

Ngưỡng nằm trong [criteria.py](../tools/criteria.py). Mã băm của tệp được lưu cùng lượt đầu tiên. Nếu tệp bị sửa sau đó, `VERDICT.md` sẽ in cảnh báo. **Không sửa ngưỡng sau khi xem kết quả.**

### Hành vi: mọi lượt đều phải thỏa

| Mã | Khẳng định | Phải thấy ở mode thiếu cơ chế | Phải thấy ở mode có cơ chế |
|---|---|---|---|
| B0 | Mọi lượt trong kế hoạch cho log hợp lệ | — | 100% |
| B1 | Hạn mức giữ được B khi A lấy hết SRAM | M0–M1: B hỏng ≥ 95% | M2–M6: B không hỏng lần nào |
| B2 | Chỉ vùng dự trữ giữ được B khi SYSTEM lấy hết SRAM | M0–M3: B hỏng ≥ 95% | M4–M6: B không hỏng lần nào |
| B3 | Đối chứng: B không cấp phát thì không bị ảnh hưởng | — | M0–M6: B không hỏng lần nào |
| B4 | Chờ bộ nhớ giúp xử lý đủ đợt ảnh | M0–M2: dưới 50% số ảnh | M3–M6: đủ 96/96 |
| B5 | Chờ bộ nhớ giúp vượt qua lúc bên nhận chậm | M0–M2: có mất ảnh | M3–M6: đủ 144/144 |
| B6 | Độ trễ ảnh về bình thường sau khi bên nhận hồi phục | — | M0–M6: về dưới 400 ms trước khi hết lượt |
| B7 | Kế thừa ưu tiên chặn được đảo ngược ưu tiên | M3–M5: chờ ≥ 300 tick | M6: chờ ≤ 100 tick |

Mỗi tiêu chí so sánh cần cả hai vế. Nếu B vẫn ổn ở mode thiếu cơ chế thì tải chưa đủ nặng, và kết quả ở mode có cơ chế không chứng minh được gì.

### Chi phí: chỉ tính trên bo

Cận xa của khoảng tin cậy 95% phải nằm trong ngưỡng, không chỉ giá trị trung bình.

| Mã | Khẳng định | Ngưỡng | Căn cứ |
|---|---|---|---|
| C1 | Chuyển ngữ cảnh gần như không đổi so với M0 | +5% | Bản vá không thêm lệnh vào đường chọn task. Cho phép lệch do vị trí mã trong bộ nhớ đệm |
| C2 | Một cặp cấp và trả 256 byte | +2.400 chu kỳ (10 µs) | Bằng 0,1% chu kỳ 10 ms của B. Phiên bản trước đo được khoảng +1.200 chu kỳ |
| C3 | Một cặp tạo và xóa queue | +2.400 chu kỳ (10 µs) | Như trên |
| C4 | M4–M6 không làm giảm tốc độ xử lý ảnh so với M3 | −5% | Phiên bản trước không thấy khác biệt |
| C5 | B đúng hạn ở M3–M6 | ≥ 99% số mẫu, mọi lượt | Phiên bản trước đạt 100% |

## 4. Sau khi đo xong

1. Đọc `VERDICT.md`. Tiêu chí nào `NOT MET` thì ghi đúng như vậy trong báo cáo, kèm số đo.
2. Lập bảng trung bình và khoảng tin cậy cho từng tải:

   ```powershell
   python tools\stats_runs.py results\board-01\ext-*.txt
   python tools\stats_runs.py results\board-01\w2-*.txt
   ```

3. Thay các bảng trong [BUILD_VERIFICATION](../BUILD_VERIFICATION.md). Số cũ thuộc phiên bản kernel trước, không trộn với số mới.
4. Đưa cả thư mục `results\board-01` vào repo, gồm cả lượt hỏng nếu có.

## 5. Hai phép thử riêng

**Stress 100.000 vòng đánh thức chéo lõi.** Đề xuất yêu cầu 10⁵ vòng cho T26. Loạt thường chạy 20.000 vòng để tiết kiệm thời gian.

```powershell
idf.py -B build/stress -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults;kernel/stress.defaults' build
idf.py -B build/stress -p COM7 flash
python tools\capture_serial.py --reset --port COM7 --seconds 900 --out build\stress-01.log
python tools\check_run.py build\stress-01.log
```

**Watchpoint quanh pool.** Dùng `idf.py menuconfig` trên một thư mục build riêng để bật bộ kiểm thử mở rộng, `CONFIG_FREERTOS_MEMDOM_GUARD` và `CONFIG_MEMDOM_GUARD_TRIP`. Firmware cố ý ghi một byte ra ngoài pool, và bo phải dừng với `Watchpoint 1 triggered`. Phép thử này đã đạt trên QEMU, chưa thử trên chip.
