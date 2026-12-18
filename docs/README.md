# Tài liệu PBL2

Đọc từ câu hỏi **sản phẩm làm gì** đến **code thực hiện và kiểm chứng ra sao**.
Đối chiếu mã nguồn và cập nhật các luồng thay đổi ngày 17/12/2026. Cài đặt/build/chạy nằm ở
[README dự án](../README.md); không lặp lại trong từng chương.

## Luồng đọc chính

| Thứ tự | Chương | Đọc xong cần hiểu |
|---|---|---|
| 1 | [Sản phẩm và quy tắc nghiệp vụ](01-product.md) | Năm tab, điều kiện thêm/sửa/bán, nút nào xóa mềm hoặc xóa thật. |
| 2 | [Dữ liệu](02-data.md) | Năm bảng/PK/FK; TXT → Row → entity trong node → con trỏ; lưu/rollback. |
| 3 | [Thiết kế OOP](03-oop-design.md) | Quyền sở hữu, association, template/kế thừa, CRUD và DI/DIP thực tế. |
| 4 | [Luồng xử lý](04-workflows.md) | Widget gọi hàm nào, kiểm tra theo thứ tự nào, đổi RAM ở đâu; contract và mã lỗi. |
| 5 | [Cấu trúc dữ liệu và thuật toán](05-algorithms.md) | Hash, trigram, Bloom/exact, index lọc và cách giữ đồng bộ khi ghi. |
| 6 | [Kiểm chứng và vấn đáp](06-verification.md) | Test nào chứng minh điều gì; lệnh chạy và bài tập lần code để vấn đáp. |

Mỗi chương có liên kết trước/tiếp và đặt sơ đồ cạnh nội dung cần giải thích.
Mở HTML để xem hình; khi xem repository trên GitHub, cần tải/mở file HTML
bằng trình duyệt. Không cần đọc riêng một mục lục sơ đồ rồi quay lại đoán ngữ cảnh.

[Phụ lục số liệu](appendix/README.md) giữ phương pháp đo, snapshot dữ liệu và
CSV/JSON lịch sử; không dùng số đo cũ làm cam kết hiệu năng bản hiện tại.

[Feature map UI để luyện vấn đáp](appendix/ui-feature-map.md) nối từng thao tác
trên năm tab với hàm UI/service; dùng mã B/P/R/S/V/C khi cùng thảo luận.

[Đợt cải thiện 17/12](06-verification.md#cải-thiện-ngày-17122026) đã triển khai
index vé theo suất, phục hồi sau lưu dở, kiểm lịch theo phòng và benchmark
đối chứng trực tiếp; giữ giới hạn typo có trigram chung.

## Quy tắc duy trì tài liệu

- Nội dung mới vào chương đúng trách nhiệm; không tạo một file .md cho mỗi
  tính năng, lần thảo luận hay phương án đã bỏ.
- Quy tắc nghiệp vụ chỉ định nghĩa ở chương 1; chương 4 mô tả cách code thi
  hành. Chương 2 giữ schema/lưu trữ; chương 3 giữ cấu trúc lớp; chương 5 giữ
  thuật toán. Dẫn liên kết thay vì chép lại cùng chính sách ở nhiều nơi.
- Sơ đồ trong `diagrams/`, số liệu trong `appendix/`; không thêm README riêng
  bên cạnh từng hình. Mỗi hình phải được dẫn từ chương giải thích nó.
- Sơ đồ phải giải thích cơ chế, không chỉ nối tên hàm: chỉ rõ input, biến/kho
  nhận dữ liệu, cách truy vấn, thay đổi trạng thái và đường lỗi. Luồng dài
  tách thành các hình nối tiếp trong cùng trang; không lược mất bước kỹ thuật
  để vừa một khung. Dùng câu đầy đủ và ví dụ bản ghi cụ thể, kèm tên hàm/source.
- Đổi nghiệp vụ/schema phải review tài liệu trước code. Sau khi đổi, cập
  nhật chương/hình/test liên quan và chạy `python3 tests/check_docs.py`.

`docs/slides` và `docs/ref` là tài liệu môn học được giữ nguyên, không thuộc
bộ tài liệu bàn giao. Bắt đầu tại [chương 1](01-product.md).
