# 1. Sản phẩm và quy tắc nghiệp vụ

[Mục lục](README.md) · Tiếp: [Dữ liệu](02-data.md)

## Sản phẩm làm gì?

Đây là ứng dụng quản lý một rạp mô phỏng, dành cho một nhân viên trên một
phiên desktop. Giao diện Qt thao tác với dữ liệu trong RAM; năm file TXT được
nạp khi mở và ghi lại khi lưu. Không có máy chủ, kết nối mạng hay DBMS.

| Yêu cầu | Chức năng đã có |
|---|---|
| FR-01 | Thêm/sửa/xóa mềm phim; tra mã, tìm tên; xem cả phim đã xóa. |
| FR-02 | Thêm/sửa/xóa mềm phòng; tự sinh và xem bố trí ghế. |
| FR-03 | Thêm/sửa/xóa suất; lọc ngày/phim/phòng/mã; kiểm chồng lịch. |
| FR-04 | Chọn suất chưa bắt đầu, chọn một ghế, xem trước và xác nhận bán tiền mặt. |
| FR-05 | Tra mã vé; xem tất cả vé, số vé và doanh thu theo ngày bán. |
| FR-06 | Nạp đủ bộ TXT; xác nhận trước khi tạo phiên từ thư mục rỗng. |
| FR-07 | Lưu toàn bộ khi thoát; lỗi lưu giữ RAM để thử lại hoặc phục hồi. |

Yêu cầu kỹ thuật: C++17/Qt 6, chạy offline (NFR-01); LinkedList, HashTable,
Matrix2D tự viết (NFR-02); thao tác lỗi không để lại dữ liệu nghiệp vụ một
phần (NFR-03); lưu lỗi không âm thầm bỏ RAM (NFR-04); mở lại giữ đúng dữ liệu
và liên kết (NFR-05). [Chương 6](06-verification.md) chỉ ra test đối chứng.

## Dùng năm tab theo công việc

| Tab | Cách dùng và điều dễ nhầm |
|---|---|
| Bán vé | Lọc ngày chiếu/phim/phòng, chọn suất rồi chọn ghế. Mặc định hôm nay; bỏ lọc ngày vẫn chỉ thấy suất chưa bắt đầu. Preview chưa giữ chỗ. |
| Phim | Tìm theo tên hoặc mã; ô trống lấy toàn bộ. Checkbox **Hiện cả đã xóa** lấy cả hai trạng thái. Thêm/sửa qua dialog, không sửa trực tiếp ô bảng. |
| Phòng & ghế | Chọn phòng để xem bố trí; đây không phải trạng thái ghế đã bán. Không có tìm tên/mã phòng hoặc xóa từng ghế. |
| Suất chiếu | Mặc định gồm lịch sử, không lọc ngày. Ngày/phim/phòng/mã kết hợp AND; nhập mã không tự bỏ các bộ lọc khác. |
| Vé và doanh thu | Chọn **ngày bán**, không phải ngày chiếu. Tra mã vé xuyên ngày sẽ đổi ngày báo cáo và chọn dòng vé; không có bảng tra cứu riêng thứ hai. |

Sau khi bán, UI tải lại ghế và chuyển tới vé vừa tạo. Đổi suất bỏ ghế đang
chọn; đổi ngày báo cáo bỏ mã/chi tiết cũ. Khi thoát, chỉ đóng sau khi lưu
thành công hoặc người dùng chủ động chọn bỏ thay đổi.

Bộ chính là [sample-reviewed](../data/sample-reviewed/README.md), snapshot
28/11/2026 17:03 UTC+07, không tự dịch lịch theo ngày máy. Chọn 28/11/2026
trong báo cáo để thấy giao dịch mẫu. Bộ `data/demo` có suất ngày 01/01/2099.
[README dự án](../README.md) hướng dẫn chạy trên bản sao để giữ nguyên snapshot.

## Thêm và sửa phải thỏa những gì?

Tên được trim khoảng trắng ASCII hai đầu rồi so trùng **chính xác**, kể cả
bản ghi đã xóa; bỏ qua chính ID đang sửa. Vì thế ` Film ` trùng `Film`, nhưng
`film` khác `Film`. Tìm kiếm không dấu/lỗi gõ là chức năng khác, không dùng
để quyết định trùng tên.

| Nhóm quy tắc | Điều kiện |
|---|---|
| BR-C01 | Phim có bất kỳ suất nào, kể cả lịch sử, được đổi tên nhưng không đổi thời lượng. |
| BR-C02/C03 | Phòng đủ hàng × ghế mỗi hàng, vị trí từ 1. Có bất kỳ suất nào thì không được sửa phòng, kể cả chỉ đổi tên. |
| BR-C04/C05 | Tên phim/phòng không trùng bản ghi khác theo quy tắc trên. Tên rỗng, ký tự điều khiển hoặc `\|` bị từ chối. |
| BR-S01/S03 | Suất thêm/sửa phải bắt đầu sau hiện tại; suất có vé không được sửa. Suất cũ chưa có vé có thể chuyển sang tương lai. |
| BR-S02/S04 | Cùng phòng không giao khoảng `[start, start + thời lượng + 15 phút nghỉ)`. Tiếp giáp được; khác phòng có thể cùng giờ. Giờ kết thúc hiển thị không gồm nghỉ. |
| BR-S05 | Suất mới dùng phim/phòng chưa xóa. Khi sửa được giữ cha cũ đã xóa, nhưng không đổi sang một cha khác đã xóa. |
| BR-T01/T02 | Ghế đúng phòng, đúng vị trí; chỉ bán khi giờ hiện tại nhỏ hơn giờ bắt đầu. |
| BR-T03/T04 | Một cặp suất–ghế chỉ bán một lần; phải xác nhận đã nhận tiền mặt. Cùng ghế ở suất khác vẫn bán được. |
| BR-T05/T06 | Vé chốt giá suất và thời điểm bán. Báo cáo đếm/cộng `unitPrice` theo ngày `soldAt`; ngày không có vé trả 0 vé/0 đồng. |

Tên phim/phòng trên vé lấy qua liên kết nên phản ánh tên hiện tại, không phải
bản sao tên lúc bán. Preview không đặt chỗ; thao tác bán luôn kiểm tra lại.
Thuật toán so lịch và chuỗi lời gọi nằm ở [chương 4](04-workflows.md).

## Nút Xóa thực sự làm gì?

| Quy tắc | UI / đối tượng | Xử lý |
|---|---|---|
| BR-D01 | Xóa phim | `softDeleteFilm`: đặt `isDeleted=true`, giữ phim, suất và vé. |
| BR-D02 | Xóa phòng | `softDeleteRoom`: đặt cờ, giữ phòng, ghế, suất và vé. |
| BR-D03 | Ghế | Không xóa riêng; sinh/thay cùng phòng chưa có suất. |
| BR-D04 | Xóa suất | `ScreeningService::erase`: xóa vĩnh viễn, chỉ khi chưa có vé. |
| BR-D05 | Vé | Không có API sửa/xóa/hủy/hoàn vé. |
| BR-D06 | Xóa thật phim/phòng | `eraseFilm/eraseRoom` là API nội bộ, không nối UI; cấm nếu còn suất. Xóa thật phòng phải xóa ghế trước. |

Chỉ Film và Auditorium có cờ xóa. Không có nút Ẩn riêng, chọn loại xóa hay
khôi phục. Đánh dấu lại không làm thay đổi thêm; sửa giữ nguyên cờ cũ.

Danh mục mặc định ẩn đã xóa; service lọc cờ **sau truy vấn**, không dựng một
kho tạm trước mọi tính năng. Index tên và Bloom vẫn giữ tên để kiểm trùng.
Xóa mềm không hủy suất, không bỏ qua chồng lịch, không ẩn lịch sử/doanh thu;
suất tương lai đã có vẫn bán nếu thỏa điều kiện bán vé.

Ngoài phạm vi: nhiều tiến trình cùng sửa, tài khoản, bán online, giữ chỗ, bán
nhiều ghế nguyên tử, in vé, thanh toán điện tử, xuất báo cáo, tổng ngày lưu
sẵn hoặc thống kê theo phim/phòng. Không có contract `canEdit/canDelete`.

Nguồn: [CatalogService](../src/services/CatalogService.cpp),
[ScreeningService](../src/services/ScreeningService.cpp),
[TicketService](../src/services/TicketService.cpp),
[CinemaWindow](../src/gui/CinemaWindow.cpp).

[Mục lục](README.md) · Tiếp: [Dữ liệu](02-data.md)
