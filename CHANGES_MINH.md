# Nhật ký commit của Minh

File này ghi lại **mọi commit Minh thêm vào trên code của Tùng**, để Tùng biết đã đổi gì, vì sao, và cần làm gì tiếp. Mỗi commit mới sẽ được ghi thêm vào đây; không xoá dòng cũ.

## Đọc trước: tóm tắt cho Tùng (cập nhật 14/11/2026)

> **Cập nhật 14/11/2026: các thay đổi này đã được đưa thẳng lên `main`** (fast-forward từ `6ddac91`, không force push), để ai mở link repo cũng thấy code mới. Lịch sử của Tùng còn nguyên: commit gốc vẫn là `6ddac91`. Muốn xem lại bản gốc thì chạy `git checkout 6ddac91`. Muốn bỏ thay đổi của Minh thì chạy `git revert 6ddac91..main`, đừng force push. Phần "Gộp nhánh nào?" bên dưới giữ lại để tham khảo; Tùng không cần gộp nữa, chỉ cần `git pull`. Các việc nhờ Tùng (build và chạy trên bo) **vẫn còn nguyên**.

### Gộp nhánh nào?

**Chỉ cần nhánh `minh/integration`.** Nhánh này chứa mọi thay đổi của Minh (commit 1–8 trong bảng bên dưới). Ba nhánh `minh/d1-validate-flag`, `minh/d10-region-isolation`, `minh/d8-d9-scenarios` là các bước trung gian nối tiếp nhau, giữ lại để xem từng phần riêng; không cần gộp chúng.

**Tình trạng so với `main`.** Ngày 14/11/2026 Minh đã kiểm tra GitHub: `main` vẫn ở `6ddac91`, không có commit mới. `minh/integration` tách thẳng từ `6ddac91`, nên gộp vào là **fast-forward, không có xung đột**. Nếu Tùng đã sửa thêm trên máy mà chưa push, hãy push lên trước rồi báo Minh để Minh rebase lại cho khớp.

**Cách xem và gộp:**

```
git fetch origin
git log --oneline main..origin/minh/integration      # các commit của Minh
git diff --stat main...origin/minh/integration       # các file bị đổi
git diff main...origin/minh/integration -- components/   # xem riêng allocator
# Khi đã đồng ý:
git checkout main
git merge --ff-only origin/minh/integration
git push origin main
```

Hoặc mở pull request trên GitHub: <https://github.com/lmhtung/os-final-term-project/compare/main...minh/integration>

### Ba thay đổi, theo thứ tự

| Mã | Thay đổi | Vì sao cần | Chi tiết |
|---|---|---|---|
| Đ1 | Tuỳ chọn Kconfig bỏ validate trong mỗi `ah_alloc`/`ah_free` | Ở `6ddac91`, mỗi dòng TIMING đo cả lượt duyệt toàn arena, không chỉ allocator | Commit 1. Mặc định **tắt**, hành vi như cũ |
| Đ10 | Cô lập lỗi theo vùng: guard 16 byte cuối mỗi vùng, cách ly vùng hỏng, API mới `ah_reset_group` | Ở `6ddac91`, A ghi tràn 1 byte là B và cả `ah_reset` đều trả `AH_CORRUPT`; không cứu được nếu không khởi động lại | Commit 4. **Đổi hành vi**, xem bảng dưới |
| Đ8 + Đ9 | Cấu hình thứ tư SHARED_QUOTA, kịch bản thứ năm B_OVER_RESERVE | Trả lời câu "ADAPTIVE khác gì heap chung + quota?" và đo đúng lúc B cần vượt phần dự trữ | Commit 6. Suite từ 36 lên 60 case |

### Những điểm đổi hành vi (cần biết khi sửa code tiếp hoặc viết báo cáo)

| Điểm | `6ddac91` | Sau khi gộp |
|---|---|---|
| Dung lượng dùng được của mỗi vùng | Cả vùng | Trừ 16 byte guard (`AH_GUARD_BYTES`). Tổng RAM vẫn 8192 byte. Số buffer của 4 kịch bản cũ **không đổi** |
| Khi metadata hỏng | Mọi API trả `AH_CORRUPT` | Chỉ thao tác cần tới vùng hỏng trả `AH_CORRUPT`; các vùng khác chạy tiếp |
| `ah_reset(policy)` | Trả `AH_CORRUPT` nếu arena hỏng | Không trả `CORRUPT` nữa. Trả `AH_BUSY` khi còn byte sống, kể cả byte kẹt trong vùng hỏng: khi đó gọi `ah_reset_group` cho nhóm đó trước |
| API mới | — | `ah_reset_group(group)`: gỡ mọi block của một nhóm và dựng lại vùng hỏng khi không còn nhóm nào giữ byte ở đó. Mọi con trỏ của nhóm đó mất hiệu lực |
| Thống kê | — | `ah_stats_t` thêm `guard_bytes`, `faulted_regions`. `ah_group_stats_t` thêm `corrupt_failures`, `group_resets` |
| Self-test | 9 | 10 (thêm `region_isolation_and_group_reset`) |
| Suite | `adaptive-v1`: 3 policy × 4 kịch bản × 3 lần = 36 case | `adaptive-v2`: 4 cấu hình × 5 kịch bản × 3 lần = 60 case; 60 dòng RESULT, 120 dòng TIMING |
| `tools/analyze_results.py` | Chỉ đọc log v1 | Đọc cả v1 và v2, tự nhận phiên bản |
| Kconfig | — | `CONFIG_AH_SKIP_PER_CALL_VALIDATION`, mặc định `n` |

Các file của Tùng (`README.md`, `BUILD_VERIFICATION.md`, `DESIGN_ADAPTIVE.md`) chỉ được **thêm** ghi chú có đánh dấu *Bổ sung (Minh)*; không dòng nào bị xoá.

### Kết quả cần lưu ý cho báo cáo

Kịch bản B_OVER_RESERVE (B xin 12 buffer trong lúc A giữ tối đa), số dự kiến trên bo: SHARED **0**, STATIC **12**, ADAPTIVE **7**, SHARED_QUOTA **8**. Nghĩa là **về dung lượng, ADAPTIVE không hơn heap chung + quota**. Lợi thế của ADAPTIVE phải được chứng minh bằng cô lập lỗi (Đ10). Minh đề xuất kịch bản tiếp theo: A ghi tràn giữa lượt, đo B ở cả 4 cấu hình. Phần này **chưa làm**.

### Đã kiểm chứng (trên PC, không phải bo)

Chạy lại ngày 14/11/2026 trên đầu nhánh `minh/integration`, ở cả hai chế độ validate:

- self-test của repo, test cô lập lỗi riêng, fuzz 200 seed × 3000 bước: PASS;
- **nguyên** `main/experiments.c` chạy trên shim FreeRTOS đa luồng (task là pthread thật): `SUITE_PASS,cases=60`; `analyze_results.py` đọc log, trả mã 0;
- 10/10 test Python của `tools/`: PASS.

Harness nằm ngoài repo, trên máy Minh. Số đo trên PC chỉ dùng để kiểm tra code đúng, **không đưa vào báo cáo**: số liệu báo cáo phải lấy từ bo.

### Việc nhờ Tùng (gộp từ các mục bên dưới)

- [ ] Đọc bảng "Những điểm đổi hành vi". Đồng ý hay không với guard 16 byte và ý nghĩa mới của `ah_reset`?
- [ ] `idf.py build` ở hai cấu hình: mặc định, và bật `CONFIG_AH_SKIP_PER_CALL_VALIDATION`. Máy Minh chưa có ESP-IDF nên **chưa build thử lần nào**; nếu lỗi biên dịch, gửi Minh log.
- [ ] Flash và chạy suite. Kỳ vọng: 10 self-test PASS, `SUITE_PASS,cases=60`, B_OVER_RESERVE khớp bảng ở mục commit 6. Lưu log của mỗi chế độ validate riêng.
- [ ] `python tools/analyze_results.py <log> --out results/<tên>` cho mỗi log.
- [ ] Nếu ổn thì gộp vào `main` theo lệnh ở trên.
- [ ] Trả lời mục "Cần Tùng trả lời" ở cuối file.


## Mốc xuất phát

| | |
|---|---|
| Code gốc của Tùng | commit `6ddac91` "Adaptive Multi-Heap + Memory QoS + OOM Fault Injection Instruction" (13/11/2026, 11:12) |
| Nhánh của Minh | `minh/d1-validate-flag`, tách từ `6ddac91` |
| Nhánh Đ10 | `minh/d10-region-isolation`, tách từ `minh/d1-validate-flag` (gồm luôn commit 1–3). Xem riêng phần Đ10: `git diff minh/d1-validate-flag..minh/d10-region-isolation` |
| Nhánh Đ8 + Đ9 | `minh/d8-d9-scenarios`, tách từ `minh/d10-region-isolation` (gồm luôn commit 1–5). Xem riêng phần này: `git diff minh/d10-region-isolation..minh/d8-d9-scenarios` |
| Cách xem toàn bộ thay đổi | `git diff 6ddac91..minh/d1-validate-flag` *(chỉ đúng cho commit 1–3; từ 14/11 dùng dòng dưới)* |
| Nhánh tích hợp (để gộp) | `minh/integration`, gồm **mọi** commit 1–8. Xem toàn bộ: `git diff 6ddac91..minh/integration` |
| Nhánh `main` của Tùng | **Chưa bị đụng tới.** Mọi thay đổi chỉ nằm trên nhánh của Minh |

## Danh sách commit

| # | Commit | Ngày | Nội dung | Đổi hành vi mặc định? |
|---|---|---|---|---|
| 1 | `8263bb4` | 13/11/2026 | Tuỳ chọn bỏ validate trong `ah_alloc`/`ah_free` khi đo độ trễ (Đ1) | **Không.** Tuỳ chọn mặc định tắt |
| 2 | `8b97de8` | 13/11/2026 | Thêm mục "Đề xuất cải tiến" vào cuối `DESIGN_ADAPTIVE.md` | Không, chỉ là tài liệu |
| 3 | `d360552` | 13/11/2026 | Thêm `CHANGES_MINH.md` | Không, chỉ là tài liệu |
| 4 | `ecace7a` | 13/11/2026 | Cô lập lỗi theo vùng: guard, cách ly vùng hỏng, `ah_reset_group` (Đ10). Nhánh `minh/d10-region-isolation` | **Có**, xem mục commit 4 |
| 5 | `25a1aac` | 13/11/2026 | Ghi commit 4 vào file này và vào `DESIGN_ADAPTIVE.md` | Không, chỉ là tài liệu |
| 6 | `190376e` | 13/11/2026 | Thêm cấu hình SHARED_QUOTA và kịch bản B_OVER_RESERVE (Đ8, Đ9). Nhánh `minh/d8-d9-scenarios` | **Có**: suite thành 60 case, log đổi thành `adaptive-v2`. Xem mục commit 6 |
| 7 | `1d55c06` | 13/11/2026 | Ghi commit 6 vào file này | Không, chỉ là tài liệu |
| 8 | `2d6b9a2` | 14/11/2026 | Tạo nhánh tích hợp `minh/integration`; thêm mục "Đọc trước" ở đầu file này và một dòng trỏ tới file này ở đầu `README.md` | Không, chỉ là tài liệu |
| 9 | (commit ghi mục này) | 14/11/2026 | Ghi chú việc đưa thẳng lên `main` (theo yêu cầu của Minh), sửa dòng trỏ trong `README.md` cho khớp | Không, chỉ là tài liệu |

---

## Commit 1 — `8263bb4`: tuỳ chọn bỏ validate khi đo (Đ1)

**Vấn đề ở `6ddac91`.** `ah_alloc` và `ah_free` gọi `validate_locked()` ở **mọi** lời gọi, trong lúc giữ mutex. Hàm này duyệt toàn bộ arena và cả hai danh sách, nên mỗi lời gọi tốn O(arena). Mọi dòng `TIMING` vì vậy đo cả lượt kiểm tra chứ không chỉ allocator.

**Đã sửa:**

| File | Thay đổi |
|---|---|
| `components/adaptive_heap/adaptive_heap.c` | Macro `AH_VALIDATE_EACH_CALL`; `ah_alloc`/`ah_free` chỉ gọi `validate_locked()` khi macro bằng 1; thêm `ah_validate_each_call()` |
| `components/adaptive_heap/include/adaptive_heap.h` | Khai báo `bool ah_validate_each_call(void)` |
| `main/Kconfig.projbuild` | Tuỳ chọn `CONFIG_AH_SKIP_PER_CALL_VALIDATION`, mặc định `n` |
| `main/experiments.c` | `SUITE_BEGIN` in thêm `validate=each_call` hoặc `validate=boundary`; dòng mô tả chế độ in cho đúng |
| `tools/analyze_results.py` | Hàm `validate_mode()`; `summary.md` ghi chế độ và chú thích thời gian theo chế độ; log cũ không có trường này được hiểu là `each_call` |
| `tools/test_analyze_results.py` | Thêm `test_validate_mode` |

**Giữ an toàn mặc định.** Tuỳ chọn đặt tên theo hướng "bỏ" (skip), nên khi không bật gì thì allocator kiểm tra như cũ. `ah_validate`, `ah_get_stats` và `ah_reset` luôn kiểm tra. Ở chế độ đo, `finish_is_clean()` vẫn gọi `ah_validate()` cuối mỗi lượt.

**Cách dùng trên bo.** `idf.py menuconfig` → **OS project demonstrations** → *Skip invariant validation inside each ah_alloc/ah_free (latency measurement)*. Chạy suite hai lần, mỗi chế độ một lần, lưu hai log riêng. Không trộn số TIMING của hai chế độ trong cùng một bảng.

**Đã kiểm chứng (native trên PC, GCC 5.3 x86-64, không phải bo):**

- Chế độ mặc định: mã máy của 15 hàm có sẵn giống hệt bản `6ddac91`, từng lệnh, ở `-O1` và `-O2`.
- Self-test `allocator_tests.c`: PASS ở cả hai chế độ.
- Fuzz 200 seed × 3000 bước × 3 policy: PASS ở cả hai chế độ.
- Test cố ý làm hỏng metadata: chế độ mặc định trả `AH_CORRUPT` như cũ; chế độ đo chạy tiếp nhưng `ah_validate()` vẫn phát hiện.
- 7/7 test Python của `tools/` PASS.

**Chưa kiểm chứng, nhờ Tùng:**

- [ ] `idf.py build` với tuỳ chọn tắt và bật (máy Minh chưa có ESP-IDF).
- [ ] Chạy suite trên bo ở cả hai chế độ, gửi hai log.

**Lưu ý.** Khi bật chế độ đo, các vòng lặp trong `take_block` và `ah_free` không còn được `validate_locked()` bảo vệ khỏi danh sách có chu trình. Chỉ dùng chế độ này để đo. Sẽ có commit riêng thêm bộ đếm bước cho các vòng lặp đó.

---

## Commit 2 — `8b97de8`: mục "Đề xuất cải tiến" trong `DESIGN_ADAPTIVE.md`

Chỉ **thêm** vào cuối file, không sửa dòng nào của Tùng. Đây là **đề xuất, chưa phải quyết định của nhóm**. Tóm tắt:

1. **Lỗi ở một vùng làm tê liệt vùng khác** (ưu tiên cao nhất). A ghi tràn 1 byte sang header vùng B, sau đó mọi thao tác của B và cả `ah_reset` đều trả `AH_CORRUPT`.
2. **Kịch bản hiện tại không phân biệt ADAPTIVE với SHARED + quota.** Khi B cần vượt 2048 byte, ADAPTIVE còn thua STATIC.
3. Validate trong mọi lời gọi làm sai số đo thời gian (commit 1 đã xử lý phần này).
4. Đo lường: in `TIMING` cho lượt stress SMP, khoá theo vùng, dùng bộ đếm chu kỳ CPU.
5. Sửa mô tả: ưu tiên CPU của B, kích thước block lớn nhất.

Mục 1, 2, 4, 5 **chưa có code**, cần thống nhất ai làm.

---

## Commit 4 — `ecace7a`: cô lập lỗi theo vùng (Đ10)

Nhánh `minh/d10-region-isolation`, tách từ `minh/d1-validate-flag`.

**Vấn đề ở `6ddac91`.** `validate_locked()` kiểm tra cả arena, và chỉ cần một chỗ hỏng là mọi API đều trả `AH_CORRUPT`. Ở ADAPTIVE, A ghi tràn đúng 1 byte sang header đầu tiên của vùng B. Sau đó B cấp phát trong vùng riêng của mình cũng `CORRUPT`, và `ah_reset` cũng `CORRUPT`, không còn cách cứu nào ngoài khởi động lại. Như vậy lỗi của A làm B chết theo, trái với mục tiêu cô lập lỗi của đề tài.

**Đã sửa:**

| Thay đổi | Chi tiết |
|---|---|
| Guard cuối mỗi vùng | 16 byte (`AH_GUARD_BYTES`) mẫu cố định ở cuối mỗi vùng, **tính trong** vùng nên tổng RAM vẫn 8192. Ghi tràn ngắn khỏi vùng A sẽ hỏng guard của A, không hỏng header vùng B, nên lỗi được quy cho A |
| Kiểm tra theo vùng | `ah_alloc` chỉ kiểm tra vùng nó cần: vùng riêng, cộng vùng chung khi phải mượn. `ah_free` chỉ kiểm tra vùng chứa con trỏ |
| Cách ly vùng hỏng | Vùng hỏng bị đánh dấu `faulted`. Lời gọi cần vùng đó trả `AH_CORRUPT`, các vùng khác chạy tiếp. Số byte mỗi nhóm giữ trong từng vùng được lưu **ngoài** arena, nên vùng hỏng không làm sai được con số này |
| `ah_reset_group(g)` (API mới) | Vùng lành: gỡ từng block của g, block của nhóm kia giữ nguyên. Vùng bị cách ly: bỏ phần của g mà không duyệt danh sách, và dựng lại vùng khi không nhóm nào còn byte ở đó. Mọi con trỏ của g mất hiệu lực, nên task của g phải dừng hoặc khởi động lại quanh lời gọi này (giống ý "reset heap + restart task" của luận văn) |
| `ah_reset(policy)` | Không còn trả `CORRUPT`. Chỉ trả `BUSY` khi còn byte sống, kể cả byte kẹt trong vùng bị cách ly: phải `ah_reset_group` các nhóm đó trước |
| Thống kê | `ah_stats_t` thêm `guard_bytes`, `faulted_regions` (bit i là vùng i). `ah_group_stats_t` thêm `corrupt_failures` và `group_resets`. `ah_get_stats` điền số liệu cả khi trả `AH_CORRUPT` |
| `main/experiments.c` | Công thức sức chứa trừ guard. Số buffer mỗi kịch bản **không đổi** (đã so trên native: bảng của `scenario_probe` giống hệt trước) |
| `main/allocator_tests.c` | Self-test mới `region_isolation_and_group_reset` cho STATIC và ADAPTIVE: A cố ý ghi tràn 1 byte, B vẫn cấp phát, giải phóng và mượn được, dữ liệu B còn nguyên, `ah_reset_group(A)` phục hồi A |
| `tools/analyze_results.py` | Thêm tên self-test mới vào danh sách bắt buộc |

**Hành vi sau sửa** (cùng phép thử như trước, A ghi tràn 1 byte khỏi vùng riêng):

| Thao tác sau sự cố | `6ddac91` | Sau Đ10 |
|---|---|---|
| B cấp phát trong vùng riêng | `CORRUPT` | **OK** |
| B mượn vùng chung (ADAPTIVE) | `CORRUPT` | **OK** |
| A cấp phát / giải phóng | `CORRUPT` | `CORRUPT` (đúng: A là nhóm gây lỗi) |
| Phục hồi | Không có, phải khởi động lại | `ah_reset_group(A)` |

**Giới hạn còn lại:**

- Ghi tràn **dài hơn 16 byte** vẫn vượt guard và chạm vùng kế bên. Lỗi vẫn bị phát hiện, nhưng cả hai vùng bị cách ly.
- Hỏng **trong vùng chung** (ADAPTIVE) chặn việc mượn của cả hai nhóm cho tới khi cả hai reset phần của mình. Phần dự trữ của mỗi nhóm vẫn dùng được.
- **SHARED** vẫn không cô lập, vì chỉ có một vùng. Đây là cấu hình đối chứng, cố ý giữ nguyên.
- Lỗi chỉ được phát hiện khi có ai kiểm tra vùng đó. Ở chế độ đo của Đ1, `ah_alloc`/`ah_free` không tự kiểm tra, nên phải chờ `ah_validate()` ở cuối lượt.

**Đã kiểm chứng (native trên PC, không phải bo):**

- Self-test của repo, gồm cả test mới: PASS ở cả hai chế độ validate.
- `isolation_test` mới, 5 nhóm tình huống (STATIC, ADAPTIVE, hỏng vùng chung, SHARED đối chứng, ghi tràn dài hơn guard), cùng `ah_reset_group` trên vùng lành ở cả 3 policy: PASS.
- Fuzz 1000 seed × 6000 bước × 3 policy (18 triệu thao tác), có gọi `ah_reset_group` ngẫu nhiên và kiểm tra dữ liệu của nhóm kia sau mỗi lần: PASS.
- Mutation: cho allocator quay lại kiểm tra cả arena như `6ddac91` thì `isolation_test` FAIL ngay. Vậy test thật sự kiểm được tính cô lập.

**Chưa kiểm chứng, nhờ Tùng:**

- [ ] `idf.py build` (máy Minh chưa có ESP-IDF).
- [ ] Chạy suite trên bo: self-test `region_isolation_and_group_reset` phải PASS, 36 case phải PASS như cũ.

---

## Commit 6 — `190376e`: cấu hình SHARED_QUOTA và kịch bản B_OVER_RESERVE (Đ8, Đ9)

Nhánh `minh/d8-d9-scenarios`, tách từ `minh/d10-region-isolation`.

**Vấn đề ở `6ddac91`.**

- Ở mọi kịch bản, B chỉ xin 4 × 256 byte, nằm gọn trong phần dự trữ của cả STATIC lẫn ADAPTIVE. Vì vậy thí nghiệm chưa bao giờ chạm tới điểm đánh đổi của ADAPTIVE: B chỉ được bảo đảm 2048 byte thay vì 4096.
- Phép so sánh không có "heap chung + quota", dù `ah_set_limit` trên SHARED đã làm được. Đây đúng là câu phản biện dễ bị hỏi nhất: "ADAPTIVE khác gì một heap chung cộng quota cho từng task?".

**Đã sửa:**

| File | Thay đổi |
|---|---|
| `main/experiments.c` | Bảng `configs[]` gồm policy + hạn mức, thay cho vòng lặp qua enum. Cấu hình thứ tư **SHARED_QUOTA**: `AH_SHARED` + `ah_set_limit(6144)` cho mỗi nhóm, cùng trần với ADAPTIVE, nên mỗi nhóm vẫn còn ít nhất 8192 − 6144 byte. Kịch bản thứ năm **B_OVER_RESERVE**: A xin 40, B xin 12 × 256 byte |
| `main/experiments.c` (`run_case`) | Khi B cần vượt phần được bảo đảm, số buffer B nhận được là **số đo**, nên chỉ kiểm tra B nhận đủ phần bảo đảm. Các kịch bản cũ vẫn kiểm tra đúng như trước. Thêm kiểm tra B không bị `QUOTA` và mọi yêu cầu của B đều được tính |
| `main/experiments.c` | `SUITE_BEGIN` đổi thành `adaptive-v2` vì tập dòng RESULT đã đổi |
| `tools/analyze_results.py` | Nhận phiên bản suite: v2 cần 4 cấu hình × 5 kịch bản và 10 self-test; log v1 cũ vẫn phân tích theo tiêu chí cũ. Bảng tổng hợp thêm cột "B yêu cầu". Self-test nào báo FAIL, kể cả không có tên trong danh sách, cũng tính là lỗi |
| `tools/test_analyze_results.py` | 10 test (thêm: log v1, phiên bản lạ, self-test lạ báo FAIL) |
| `README.md`, `BUILD_VERIFICATION.md` | Thêm ghi chú về 60 case và `adaptive-v2`, **không xoá chữ cũ** |

**Kết quả dự kiến trên bo** (header 16 byte), kịch bản B_OVER_RESERVE:

| Cấu hình | A nhận | B nhận / 12 | B được bảo đảm |
|---|---:|---:|---:|
| SHARED | 30 | 0 | 0 |
| STATIC | 15 | 12 | 15 |
| ADAPTIVE | 22 | 7 | 7 |
| SHARED_QUOTA | 22 | **8** | 7 |

Số này tính bằng một mô hình tính tay (`native/model_scenarios.py`, ngoài repo). Ở header 32 byte, mô hình khớp 16/16 dòng với số native, nên đáng tin; nhưng vẫn phải chờ log trên bo.

**Kết luận trung thực:** xét riêng về dung lượng, heap chung + quota **không thua** ADAPTIVE. Nó còn cho B thêm 1 buffer, vì heap chung không lãng phí phần lẻ ở đuôi mỗi vùng. Lợi thế của ADAPTIVE phải đến từ **cô lập lỗi** (commit 4). Hiện chưa có kịch bản nào đo lợi thế đó; đây là việc tiếp theo nên làm.

**Đã kiểm chứng (trên PC, không phải bo):**

- Chạy **nguyên** `main/experiments.c` trên PC bằng shim FreeRTOS đa luồng (task là pthread thật; harness ở `native/`, ngoài repo): **60/60 case PASS** ở cả hai chế độ validate, kể cả stress 2 luồng. `analyze_results.py` đọc log và trả mã 0.
- Mutation bỏ `ah_set_limit` thì suite FAIL ở case 12 (SHARED_QUOTA, PRESSURE). Vậy assert mới thật sự có tác dụng.
- Bản gốc `6ddac91` chạy qua cùng shim: 36/36 PASS. Vậy shim không làm sai kết quả.

**Chưa kiểm chứng, nhờ Tùng:**

- [ ] `idf.py build`.
- [ ] Chạy suite trên bo; kỳ vọng `SUITE_PASS,cases=60`, B_OVER_RESERVE ra đúng bảng trên.

---

## Cần Tùng trả lời

- Còn code nào chưa push lên GitHub không? (GitHub hiện chỉ có `6ddac91`.)
- Muốn nhận code bằng pull request, hay tự kéo nhánh từ repo của Minh?
- Ai làm mục 1 (cô lập lỗi theo vùng) và phần criticality + thu hồi theo áp lực?
- *(Bổ sung 14/11.)* Gộp bằng `git merge --ff-only` hay qua pull request? Minh không tự đụng vào `main`.
  *(Cập nhật cùng ngày: Minh đã quyết định đưa thẳng lên `main` để mọi người mở link repo là thấy code; xem ghi chú ở đầu mục "Đọc trước". Nếu Tùng không đồng ý, báo Minh để `git revert`.)*
- *(Bổ sung sau commit 4.)* Mục 1 Minh đã làm ở nhánh `minh/d10-region-isolation`. Tùng xem thiết kế guard + `ah_reset_group` có ổn không, nhất là việc guard lấy 16 byte trong mỗi vùng.

---

## Nhánh `minh/d16-instance-api` (22/11/2026): API phục hồi theo từng instance (Đ16)

Tách từ `9e50b2a` (camera demo của Tùng). Chỉ cần gộp nhánh này, fast-forward, không xung đột.

**Vấn đề.** Từ `9e50b2a`, khi build camera demo có 2 instance: instance 0 cho SHARED, instance 1 cho ADAPTIVE. Nhưng `ah_reset_group`, `ah_validate`, `ah_set_limit`, `ah_inject_every`, `ah_get_map` vẫn ghi cứng `&instances[0]`. Nếu instance 1 hỏng metadata thì `free` trả `CORRUPT`, `ah_instance_reset` trả `BUSY` mãi (byte kẹt trong vùng bị cách ly), và không hàm nào gỡ được. Mọi lượt RUN sau đó báo `HEAP_START` cho đến khi khởi động lại bo. Đã tái hiện trên PC.

| File | Thay đổi |
|---|---|
| `components/adaptive_heap/adaptive_heap.c` | Thêm `ah_instance_reset_group`, `ah_instance_validate`, `ah_instance_get_map`, `ah_instance_set_limit`, `ah_instance_inject_every`. Thân hàm giữ nguyên, chỉ nhận `instance` thay vì `&instances[0]` và từ chối `NULL`. `ah_instance_inject_every` trả `ah_result_t` (bản cũ là `void`). Năm hàm `ah_*` cũ thành wrapper một dòng cho instance 0, **không đổi hành vi** của suite, Heap Lab, self-test |
| `components/adaptive_heap/include/adaptive_heap.h` | Khai báo 5 hàm mới |
| `main/camera_demo.c` | Hàm `reset_lane_heap()`: nếu reset đầu lượt RUN trả `BUSY` thì in `ESP_LOGW`, gọi `ah_instance_reset_group` cho A và B, reset lại một lần. An toàn vì lúc đó không task nào giữ con trỏ: `process_frame` luôn giải phóng mọi tile trước khi bật cờ DONE, task nhiệt độ xin rồi trả ngay và đã dừng. `camera_demo.py` bỏ qua dòng không có tiền tố `CAMERA <seq>` nên giao thức không đổi |

**Đã kiểm chứng (trên PC, không phải bo):**

- Test mới `native/instance_test.c` (harness ngoài repo), build với `-DCONFIG_APP_CAMERA_DEMO=1` và shim FreeRTOS đa luồng: 42 kiểm tra PASS ở cả hai chế độ validate. Gồm: hai lane chạy song song 300 vòng cùng luồng nhiệt độ, không ghi đè dữ liệu, không rò block; con trỏ chéo instance bị từ chối; injection và hạn mức của instance 1 không lan sang instance 0; vùng hỏng của instance 1 bị cách ly và hiện ô `X` trên map, instance 0 không; `ah_reset_group` cũ vẫn chỉ tác động instance 0; `ah_instance_reset_group(instance 1, A)` cứu được instance 1.
- Toàn bộ bộ test native (self-test, fuzz 1,8 triệu thao tác, suite 60 case + `analyze_results`, 10 test Python) PASS trên nhánh này.

**Chưa kiểm chứng, nhờ Tùng:**

- [ ] `idf.py build` cấu hình camera demo (máy Minh chưa có ESP-IDF, nên `camera_demo.c` chưa được compile).
- [ ] Chạy camera demo một lượt trên bo để chắc không đổi kết quả.

**Ghi chú review `9e50b2a` (không sửa trong nhánh này, chờ Tùng):**

- Vòng nhận ACK chạy trong task chính (ưu tiên 1, lõi 0), cùng lõi với lane SHARED (ưu tiên 3); SHARED cần 2 lô, ADAPTIVE cần 3 lô qua UART chung. Dòng "chính sách nào gửi đủ ảnh trước" có thể lệch vì lõi và UART, không phải vì heap. Nhờ Tùng chạy thêm một lượt đổi lõi hai lane.
- SHARED mất mẫu nhiệt độ vì sau 30 tile chỉ dư 16 byte, nhỏ hơn block 32 byte của B. Đổi cỡ tile hoặc guard có thể làm mất hiện tượng này, báo cáo nên ghi rõ điều kiện.
- Lặt vặt: README lại có `B:\OS\os-btl`; `tools/heap_lab.py` dòng 463 không đặt lại chính sách trên GUI khi lệnh MODE trả `BUSY`; `camera_demo.py` cần Python ≥ 3.10; nên in `uxTaskGetStackHighWaterMark` của hai task lọc ảnh (stack 4096 byte).

---

## Nhánh `minh/d19-demo-tool-fixes` (22/11/2026): các điểm nhỏ trong demo và tool (Đ19)

Tách từ `minh/d16-instance-api`, nên **chứa luôn Đ16**. Tùng chỉ cần gộp nhánh này (fast-forward từ `9e50b2a`, không xung đột).

| File | Thay đổi |
|---|---|
| `README.md` | Phần camera demo: dòng `Set-Location -LiteralPath 'B:\OS\os-btl'` thành chú thích "chạy tại thư mục gốc của repo", vẫn giữ nguyên chữ của Tùng trong chú thích. Thêm ghi chú: `camera_demo.py` cần Python 3.10 + pySerial, và dòng `CAMERA_DIAG` bên dưới. Các chỗ `B:\` khác chưa đụng |
| `tools/heap_lab.py` | (1) Phản hồi lệnh MODE, kể cả khi `BUSY`, và lệnh kết nối luôn đặt ô chọn về chính sách bo đang chạy. Trước đây đổi chính sách thất bại thì GUI vẫn hiện chính sách mới. (2) `Uart.blocks_consistent`: allocator không tính block trong vùng bị cách ly vào `live`, nhưng firmware vẫn liệt kê handle của chúng. Khi map có ô `X` thì chỉ đòi `live ≤ số handle`, để GUI hiện được bản đồ và `CORRUPT` thay vì báo "không nhất quán" rồi ngắt kết nối |
| `tools/camera_demo.py` | Kiểm tra Python ≥ 3.10 trước mọi import khác (file dùng `int \| None`), báo rõ thay vì lỗi khó hiểu |
| `main/camera_demo.c` | Hàm `diag()`: dòng `CAMERA_DIAG,...` ghi qua cùng driver UART với `emit()`, nên không chen vào bản tin; `camera_demo.py` bỏ qua vì không có tiền tố `CAMERA,<id>,`. Sau mỗi lượt chạy đủ in `stack_free_bytes` (byte stack còn trống ít nhất) của 2 task lọc ảnh, task nhiệt độ, task chính. Cảnh báo phục hồi của Đ16 cũng chuyển sang `diag()` thay cho `ESP_LOGW` (vì log ESP đi đường stdout, có thể chen vào bản tin của driver UART) |

**Đã kiểm chứng (trên PC, không phải bo):**

- Test mới cho hai tool (harness `native/test_host_tools.py`, ngoài repo, pySerial được thay bằng module giả): 9 test PASS. Trên `9e50b2a` gốc, đúng 3 test của các điểm trên FAIL, 6 test còn lại PASS.
- Compile kiểm tra `main/camera_demo.c` và `main/heap_lab.c` bằng header giả của ESP-IDF (`native/esp_stub/`, `gcc -fsyntax-only`): PASS. Thử gọi một hàm không tồn tại thì bị bắt. Cách này **không** thay được `idf.py build`.
- Toàn bộ bộ test native (kể cả `instance_test` của Đ16) PASS.

**Nhờ Tùng:**

- [ ] `idf.py build` cấu hình camera demo và cấu hình Heap Lab.
- [ ] Chạy camera demo một lượt, gửi Minh dòng `CAMERA_DIAG,stack_free_bytes,...` trong log UART. Nếu task lọc ảnh còn dưới khoảng 512 byte thì nên tăng `STACK_BYTES`.
