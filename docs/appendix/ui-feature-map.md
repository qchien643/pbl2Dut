# Feature map UI — khung thảo luận và vấn đáp

[Mục lục](../README.md) · [Quy tắc nghiệp vụ](../01-product.md) · [Luồng chi tiết](../04-workflows.md)

Đối chiếu code ngày 18/12/2026. Mỗi mã đại diện một tính năng để tiện trao
đổi, ví dụ: **P4 — Thêm phim**. Đây là bản đồ điểm vào code, không thay thế
việc đọc thân hàm hoặc các quy tắc ở chương 1.

## Cách dùng khi luyện vấn đáp

Với mỗi mã, lần theo: **thao tác UI → hàm UI → service → repository/index
→ kết quả hoặc lỗi → UI cập nhật**. Khi học, cần trả lời:

1. Input lấy từ widget nào, ID được lấy ở đâu?
2. Những điều kiện nào được kiểm, theo thứ tự nào?
3. Hàm nào tra dữ liệu, hàm nào thực sự thay đổi dữ liệu?
4. Đối tượng nằm ở đâu, con trỏ trỏ tới ai, index nào được dùng?
5. Thành công/lỗi trả về UI ra sao? Đã ghi TXT hay mới đổi RAM?

Các hàm UI dưới đây thuộc [CinemaWindow.cpp](../../src/gui/CinemaWindow.cpp).
`FilmDialog`, `RoomDialog`, `ScreeningDialog` cũng được định nghĩa trong file này.
Trong bảng, tên service chỉ **hàm nghiệp vụ được gọi**, không phải sự kiện Qt.

## 1. Tab Bán vé

Nguồn: [ScreeningService](../../src/services/ScreeningService.cpp) · [TicketService](../../src/services/TicketService.cpp).

| Mã | Thao tác / tính năng | Điểm vào UI → service |
|---|---|---|
| B1 | Xem, lọc suất theo ngày chiếu/phim/phòng | `refreshSaleScreenings()` → `ScreeningService::list(..., true, ...)`; xóa lựa chọn cũ |
| B2 | Chọn suất, xem thông tin và ghế trống/đã bán | `refreshSaleSeats()` tra suất gốc, dựng sơ đồ rồi lưu con trỏ vào `SaleTabState` |
| B3 | Chọn một ghế trống, xem trước thông tin bán | `selectSaleSeat()` → `checkSaleTime(*saleState_.screening)`; hiện tên ghế từ hàng/cột, nhớ seatId |
| B4 | Xác nhận đã nhận tiền mặt và bán vé | `sellTicket()` → hộp xác nhận dùng thông tin đã hiện → `sell(suất, seatId, true)` |

- Chỉ lấy suất **chưa bắt đầu**, kể cả khi bỏ lọc ngày; mặc định lọc hôm nay.
- Chọn ghế chưa tạo vé, chưa giữ chỗ. B3 chỉ kiểm giờ chiếu; B4 kiểm đủ
  điều kiện tại `sell()`, sau khi xác nhận. Không gọi `preview()` từ UI.
- SeatMap tra ghế theo roomId và vé theo screeningId; trạng thái đã bán
  chỉ nằm trong từng ô của bản đồ suất, không nằm trong Seat.
- Bán thành công: tải lại ghế, điền mã vé và gọi `lookupTicket()` để cập nhật
  báo cáo/chi tiết. Không tự chuyển tab; chưa ghi TXT. Mỗi lần bán một ghế.

## 2. Tab Phim

Nguồn: [CatalogService](../../src/services/CatalogService.cpp) · [FilmRepository](../../src/repositories/FilmRepository.cpp).

| Mã | Thao tác / tính năng | Điểm vào UI → service |
|---|---|---|
| P1 | Xem danh sách; bật/tắt “Hiện cả đã xóa” | `refreshFilms()` → `CatalogService::films()` |
| P2 | Tìm phim theo tên | `refreshFilms()` → `films(titlePart, ...)` |
| P3 | Tra phim theo mã | `refreshFilms()` → `film(id)`; UI áp tùy chọn hiện đã xóa |
| P4 | Thêm phim: tên, thời lượng | `editFilm(true)` → `FilmDialog` → `addFilm()` |
| P5 | Sửa phim được chọn | `editFilm(false)` → `FilmDialog` → `updateFilm()` |
| P6 | Xóa phim sau xác nhận | `deleteFilm()` → `softDeleteFilm()` |

- Ô tìm trống lấy toàn bộ theo tùy chọn hiện đã xóa; chọn dòng rồi sửa hoặc
  nhấp đúp để mở dialog. Không sửa trực tiếp ô bảng.
- Tìm gần đúng dùng trigram/matcher; kiểm tên trùng dùng Bloom rồi xác nhận
  exact. Đây là **hai luồng khác nhau**.
- Phim có suất được đổi tên nhưng không đổi thời lượng.
- Xóa là đặt cờ, giữ phim/suất/vé; không có nút khôi phục hoặc xóa thật.

## 3. Tab Phòng & ghế

Nguồn: [CatalogService](../../src/services/CatalogService.cpp) · [RoomStorage](../../src/repositories/RoomStorage.cpp).

| Mã | Thao tác / tính năng | Điểm vào UI → service |
|---|---|---|
| R1 | Xem phòng; bật/tắt “Hiện cả đã xóa” | `refreshRooms()` → `CatalogService::rooms()` |
| R2 | Thêm phòng và tự sinh ghế theo hàng × ghế mỗi hàng | `editRoom(true)` → `RoomDialog` → `addRoom()` |
| R3 | Sửa tên hoặc kích thước phòng | `editRoom(false)` → `RoomDialog` → `updateRoom()` |
| R4 | Xóa phòng sau xác nhận | `deleteRoom()` → `softDeleteRoom()` |
| R5 | Chọn phòng để xem bố trí ghế | `refreshRoomSeats()` → `CatalogService::seatMap()` → `listByRoom()` |

- Sơ đồ này chỉ thể hiện **bố trí**, không thể hiện ghế đã bán theo suất.
- Phòng có bất kỳ suất nào bị chặn sửa, kể cả chỉ đổi tên.
- Thêm/sửa phòng đi qua `prepareSeats()` và `RoomStorage::save()`; cần hiểu
  stagedSeats, `relinkSeats()` và `replaceWith()` khi lần sâu R2/R3.
- Xóa mềm giữ phòng/ghế/suất/vé. Không có tìm tên/mã phòng, sửa/xóa từng ghế
  hoặc nút khôi phục phòng.

## 4. Tab Suất chiếu

Nguồn: [ScreeningService](../../src/services/ScreeningService.cpp) · [ScreeningRepository](../../src/repositories/ScreeningRepository.cpp).

| Mã | Thao tác / tính năng | Điểm vào UI → service |
|---|---|---|
| S1 | Xem, lọc ngày/phim/phòng/mã suất | `refreshScreenings()` → `list(..., false, ...)`; UI lọc tiếp mã |
| S2 | Thêm suất: phim, phòng, giờ bắt đầu, giá vé | `editScreening(true)` → `ScreeningDialog` → `add()` |
| S3 | Sửa suất được chọn | `editScreening(false)` → `ScreeningDialog` → `update()` |
| S4 | Xóa suất sau xác nhận | `deleteScreening()` → `erase()` |

- Xem được **cả lịch sử**, mặc định không lọc ngày; các điều kiện kết hợp AND.
- S2/S3 kiểm cha, thời gian và chồng lịch: index roomId lấy suất cùng phòng
  trên mọi ngày, rồi so khoảng phút tuyệt đối có thêm 15 phút nghỉ.
- Suất đã có vé không được sửa/xóa. Xóa suất là **xóa vĩnh viễn**.
- Suất mới không dùng phim/phòng đã xóa; khi sửa được giữ cha cũ đã xóa,
  không đổi sang một cha khác đã xóa. Suất đã có không bị hủy bởi xóa mềm cha.

## 5. Tab Vé và doanh thu

Nguồn: [TicketService](../../src/services/TicketService.cpp).

| Mã | Thao tác / tính năng | Điểm vào UI → service |
|---|---|---|
| V1 | Chọn ngày, xem tất cả vé đã bán trong ngày | `refreshRevenue()` → `listBySaleDate()` |
| V2 | Xem số vé và tổng doanh thu ngày chọn | `refreshRevenue()` → `revenue()` |
| V3 | Nhập mã rồi bấm Tìm vé hoặc Enter, tra xuyên ngày | `lookupTicket()` → `find()` → đổi ngày báo cáo → `refreshRevenue(id)` và `showTicketDetails(id)` |
| V4 | Chọn dòng vé để xem đầy đủ chi tiết | Sự kiện chọn dòng → `showTicketDetails()` → `find()` |

- Báo cáo theo **ngày bán `soldAt`**, không phải ngày chiếu; mặc định hôm nay.
- Tổng tiền cộng **giá lịch sử `unitPrice`** trong vé; ngày không vé trả 0/0.
- V1/V2 cùng một lần cập nhật màn hình nhưng gọi hai hàm riêng, đều quét vé
  theo ngày bán. Index vé theo suất không phục vụ báo cáo ngày.
- Tên phim/phòng đọc qua association, phản ánh tên hiện tại.
- Không có sửa/hủy/hoàn tiền/in vé hoặc xuất báo cáo.

## 6. Mở ứng dụng, trạng thái phiên và lưu dữ liệu

Nguồn: [main.cpp](../../src/main.cpp) · [CinemaDatabase](../../src/persistence/CinemaDatabase.cpp).

| Mã | Tính năng | Điểm vào / luồng chính |
|---|---|---|
| C1 | Mở ứng dụng, nạp năm bảng TXT | `main()` → `loadCinemaDatabase()` → `CinemaDatabase::load()` |
| C2 | Xác nhận tạo phiên khi thư mục rỗng | `load()` trả `NeedsEmptyConfirmation` → xác nhận → `load(true)` |
| C3 | Phục hồi lần lưu bị ngắt, nếu có backup hợp lệ | `canRecoverInterruptedSave()` → xác nhận → `recoverInterruptedSave()` → `load()` |
| C4 | Hiển thị có thay đổi chưa lưu | `updateStatus()` → `CinemaDatabase::isDirty()` |
| C5 | Bấm Lưu và thoát hoặc đóng cửa sổ | `closeEvent()` → xác nhận → `retryRecovery()` nếu cần → `save()` |

- Các thao tác thêm/sửa/xóa/bán đổi RAM; C5 mới ghi lại TXT.
- Hủy xác nhận thoát: giữ cửa sổ mở, **không phải bỏ thay đổi rồi thoát**.
- Lưu lỗi: giữ RAM và cửa sổ; phục hồi sau khởi động lại cần xác minh đủ bộ
  backup trước khi thay file. Không cam kết an toàn mất điện/multi-writer.
- Lỗi nghiệp vụ: service ném `ApplicationError`; UI dùng `errorText()` và
  [ErrorMessages](../../src/gui/ErrorMessages.cpp) để hiện tiếng Việt.

## Thứ tự thảo luận gợi ý

**P4 → P2 → P5/P6 → R2/R3 → S2/S3 → B2/B3/B4 → V1–V4 → C1/C3/C5.**

Đi từ thao tác ghi đơn giản đến index, association, nghiệp vụ và phục hồi.
Không cần học tất cả hàm của một tầng trước khi hiểu một tính năng trọn vẹn.
