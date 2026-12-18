# Tài liệu tham khảo cho đề xuất kernel

Danh sách nguồn dùng trong `docs/de-xuat-kernel/DeXuat_PhatTrien_Kernel.pdf`. BibTeX: `docs/de-xuat-kernel/references.bib`.

Chỉ có **một** bài được tải toàn văn và để trong thư mục này (bài Tock). Các nguồn còn lại là trang tài liệu đọc trực tuyến, hoặc bài báo mới đọc abstract / metadata; mở chúng qua DOI hoặc thư viện trường.

## Bài báo

| Khóa BibTeX | Bài | Mức đã đọc | Tệp / liên kết |
|---|---|---|---|
| `levy2017tock` | Levy et al. (2017). *Multiprogramming a 64 kB Computer Safely and Efficiently*. SOSP '17. | Toàn văn (§3–4: grants) | [`levy2017tock_Multiprogramming-64kB-Computer_SOSP17.pdf`](levy2017tock_Multiprogramming-64kB-Computer_SOSP17.pdf) · https://doi.org/10.1145/3132747.3132786 |
| `rajkumar1997resource` | Rajkumar et al. (1997). *Resource Kernels: A Resource-Centric Approach to Real-Time and Multimedia Systems*. | Abstract | https://doi.org/10.1117/12.298417 |
| `lipari2003partitioning` | Lipari & Bini (2003). *Resource Partitioning among Real-Time Applications*. ECRTS. | Abstract | https://doi.org/10.1109/EMRTS.2003.1212738 |
| `masmano2004tlsf` | Masmano et al. (2004). *TLSF: A New Dynamic Memory Allocator for Real-Time Systems*. ECRTS. | Abstract | https://doi.org/10.1109/EMRTS.2004.1311009 |
| `puaut2002dsa` | Puaut (2002). *Real-Time Performance of Dynamic Memory Allocation Algorithms*. ECRTS. | Abstract | https://doi.org/10.1109/EMRTS.2002.1019184 |
| `inam2011hsf` | Inam et al. (2011). *Support for Hierarchical Scheduling in FreeRTOS*. ETFA. | Abstract | https://doi.org/10.1109/ETFA.2011.6059016 |
| `musaddiq2018iotos` | Musaddiq et al. (2018). *A Survey on Resource Management in IoT Operating Systems*. IEEE Access. | Abstract | https://doi.org/10.1109/ACCESS.2018.2808324 |
| `kim2018minion` | Kim, C. H. et al. (2018). *Securing Real-Time Microcontroller Systems through Customized Memory View Switching*. NDSS. | Chỉ metadata | https://doi.org/10.14722/ndss.2018.23107 |
| `kim2013memres` | Kim, H. & Rajkumar (2013). *Memory Reservation and Shared Page Management for Real-Time Systems*. JSA. | Chỉ metadata | https://doi.org/10.1016/j.sysarc.2013.07.002 |
| `giannessi2024rtmimalloc` | Giannessi et al. (2024). *RT-Mimalloc: A New Look at Dynamic Memory Allocation for Real-Time Systems*. RTAS. | Chỉ metadata | https://doi.org/10.1109/RTAS61025.2024.00022 |

## Tài liệu kỹ thuật (đọc trực tuyến)

| Khóa BibTeX | Nguồn | Mức đã đọc | Liên kết |
|---|---|---|---|
| `zephyr_heap` | Zephyr: Memory Heaps (`k_heap_alloc` có timeout) | Toàn trang | https://docs.zephyrproject.org/latest/kernel/memory_management/heap.html |
| `zephyr_memdomain` | Zephyr: Memory Domains and Thread Resource Pools | Toàn trang | https://docs.zephyrproject.org/latest/kernel/usermode/memory_domain.html |
| `threadx_ch3` | Eclipse ThreadX docs, Chapter 3: Memory Byte Pools | Mục Memory Byte Pools | https://github.com/eclipse-threadx/rtos-docs/blob/main/rtos-docs/threadx/chapter3.md |
| `linux_cgroupv2` | Linux: Control Group v2, Memory controller | Mục Memory | https://docs.kernel.org/admin-guide/cgroup-v2.html |
| `espidf_src` | ESP-IDF source: `components/freertos` (`heap_idf.c`, `tasks.c`, `idf_additions.h`), `esp_cpu.h`, `esp_heap_caps.h` | Mã nguồn nhánh `master` (18/12/2026) | https://github.com/espressif/esp-idf |

## Bản quyền

Bài Tock: © 2017 các tác giả. Thông báo trên trang 1 của bài cho phép sao chép để dùng cá nhân hoặc trong lớp học, không vì mục đích thương mại, với điều kiện bản sao giữ nguyên thông báo bản quyền và trích dẫn đầy đủ ở trang đầu. Tệp trong thư mục này là bản gốc, còn nguyên thông báo đó, và chỉ dùng cho bài tập lớn của nhóm.
