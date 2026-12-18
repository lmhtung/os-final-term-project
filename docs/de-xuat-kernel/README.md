# Đề xuất phát triển: memory domain trong nhân FreeRTOS (ESP32-S3)

| Tệp | Nội dung |
|---|---|
| `DeXuat_PhatTrien_Kernel.pdf` | Bản đề xuất (18 trang). Phần sửa nhân được đánh dấu **đỏ / nhãn KERNEL**; SDK giữ nguyên là **cam**; tầng ứng dụng là **xanh**. |
| `DeXuat_PhatTrien_Kernel.tex` | Mã nguồn LaTeX của PDF. |
| `references.bib` | BibTeX của các tài liệu tham khảo (danh mục APA trong PDF được viết tay, không sinh từ tệp này). |

Đọc nhanh: trang 1 có bảng "phần nào là kernel"; mục 4 (K1–K6) là toàn bộ thay đổi trong nhân; mục 8.3 là checklist minh chứng "đã tác động kernel"; Phụ lục B ánh xạ từng tệp trong repo sang tầng.

## Biên dịch lại

Cần TeX Live có XeLaTeX, các font TeX Gyre (Termes, Heros) và Latin Modern Mono:

```bash
cd docs/de-xuat-kernel
xelatex DeXuat_PhatTrien_Kernel.tex
xelatex DeXuat_PhatTrien_Kernel.tex   # lần 2 để cập nhật mục lục
```

Tệp phụ (`*.aux`, `*.log`, `*.out`, `*.toc`) có thể xóa sau khi biên dịch.
