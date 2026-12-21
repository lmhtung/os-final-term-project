# Thử nghiệm bổ sung trên ESP32-S3 N16R8

Mỗi bản M6 thử lỗi chỉ thay đổi một vị trí trong bản sao của nhân. Đối chứng sạch chạy trước và sau nhóm 16 bản này. Bằng chứng lấy từ nhật ký UART của bo. Các phép thử ở đây được tổng hợp riêng với 70 lượt đo tải.

| Ca | Kết quả | Bằng chứng |
|---|---|---|
| [stress](stress.uart) | PASS | `M6  frames=96/96  fps=7.84  on_time=1225/1225  complete_and_on_time=yes  extended=PASS` |
| [control-before](control-before.uart) | PASS | `M6  frames=96/96  fps=7.84  on_time=1225/1225  complete_and_on_time=yes  extended=PASS` |
| [fault-01](fault-01.uart) | NAMED | `CHECK,objects=FAIL,child_domain=1,before=4224,held=5328,after=6448` |
| [fault-02](fault-02.uart) | NAMED | `LEAK,domain=2,records=1,sram=0,psram=0,pending=0,pool=0` |
| [fault-03](fault-03.uart) | PREFLIGHT_ONLY | `END,FAIL,preflight` |
| [fault-04](fault-04.uart) | NAMED | `T01,child_domain=3,refused=2/4,result=FAIL` |
| [fault-05](fault-05.uart) | NAMED | `T15,foreign_free=1,pool_misuse_ignored=1,result=FAIL` |
| [fault-06](fault-06.uart) | NAMED | `T15,foreign_free=1,pool_misuse_ignored=1,result=FAIL` |
| [fault-07](fault-07.uart) | NAMED | `T03,stack=1,tcb=0,record=1,result=FAIL` |
| [fault-08](fault-08.uart) | NAMED | `T09,sram=1,psram=1,unsupported_refused=4/4,oversize_refused=1,result=FAIL` |
| [fault-09](fault-09.uart) | NAMED | `T03,stack=1,tcb=1,record=0,result=FAIL` |
| [fault-10-extended](fault-10-extended.uart) | NAMED | `ZOMBIE,step=bench,tasks=2` |
| [fault-11](fault-11.uart) | NAMED | `INVERSION,hog_ms=300,high_wait_ticks=38,low_prio_waiting=6,low_prio_after=6,served_before_hog_ends=YES,result=FAIL` |
| [fault-12](fault-12.uart) | NAMED | `T19,floor=2097152,top=7864320,edge_rounds=100,limit_changes=1,data_intact=1,limit_covers_use=1,result=FAIL` |
| [fault-13](fault-13.uart) | NAMED | `T17,budget=tight,ops_per_task=10000,tasks=4,served=19742,denied=538,corrupt=0,a_in_pool=0,snapshots=2,broken=1,result=FAIL` |
| [fault-14](fault-14.uart) | PREFLIGHT_ONLY | `END,FAIL,preflight` |
| [fault-15](fault-15.uart) | NAMED | `T27,delete_blocked=FAIL` |
| [fault-16](fault-16.uart) | NAMED | `T26,rounds=7,blocked=5,lost=5,result=FAIL` |
| [control-after](control-after.uart) | PASS | `M6  frames=96/96  fps=7.84  on_time=1225/1225  complete_and_on_time=yes  extended=PASS` |
| [guard](guard.uart) | PASS | `Debug exception reason: Watchpoint 1 triggered` |

Mã nguồn từng lỗi nằm trong danh sách FAULTS của [fault_injection.py](../../tools/fault_injection.py). NAMED là lỗi có bản ghi chẩn đoán, PREFLIGHT_ONLY là lỗi chỉ có END,FAIL,preflight. Phân loại tự động ban đầu trong manifest.json giữ nguyên. Ca 10 được đo lại với cùng firmware và thời gian thu dài hơn (recheck.json). Xem review.json để đối chiếu. PASS ở ca guard yêu cầu điểm giám sát phần cứng số 1 kích hoạt khi ghi vượt vùng dự trữ.
