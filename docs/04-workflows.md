# 4. Luồng xử lý: từ widget đến kết quả

Trước: [OOP](03-oop-design.md) · [Mục lục](README.md) · Tiếp: [Thuật toán](05-algorithms.md)

## Contract C++ tại ranh giới UI–service

CinemaWindow nhận ba service và CinemaDatabase qua constructor. Nút/slot đọc
widget, truyền tham số C++ vào service, nhận giá trị/reference hoặc exception,
rồi cập nhật widget. Không có HTTP/JSON, controller hay response wrapper.

| Input | Quy ước |
|---|---|
| ID | `EntityId=int64_t > 0`; backend sinh khi thêm. Widget giữ ID, không giữ địa chỉ hay dùng số dòng làm ID. |
| Tên | `string` UTF-8; constructor trim ASCII hai đầu, kiểm rỗng/ký tự cấm. |
| Số/tiền | Số nguyên dương, phút/VND; kiểm parse và tràn. |
| Ngày/giờ | `YYYY-MM-DD` / `YYYY-MM-DD HH:MM`, giờ địa phương đến phút. |
| Lọc suất | Ngày rỗng hoặc ID=0 bỏ điều kiện; điều kiện bật kết hợp AND. |
| Output danh sách | Truyền `result`; chỉ thay khi truy vấn thành công. Không phân trang/sort backend. |

`addFilm/addRoom/ScreeningService::add/TicketService::sell` trả ID;
update/delete trả void. `film/room/find` trả chi tiết hoặc ném NotFound.
Chữ ký đầy đủ ở [CatalogService.h](../src/services/CatalogService.h),
[ScreeningService.h](../src/services/ScreeningService.h),
[TicketService.h](../src/services/TicketService.h).

## Phim: thêm, sửa, tìm và đánh dấu xóa

`editFilm` mở FilmDialog. Khi xác nhận, `addFilm` lấy nextId, tạo Film để
trim/validate, gọi `requireUniqueFilmTitle` rồi `insert` và kiểm kết quả ghi.
Kiểm trùng dùng Bloom + posting + so tên chính xác, được giải thích ở chương 5.
Thành công trả ID; UI bỏ từ tìm và chọn lại phim. Lỗi giữ nguyên dialog.

`updateFilm` tra phim, tạo candidate giữ cờ xóa, chặn đổi thời lượng nếu có
suất, kiểm tên rồi update. `deleteFilm` xác nhận và gọi `softDeleteFilm`, chỉ
update cờ; đã xóa thì return, không dirty thêm, không xóa con.

`refreshFilms` có ba nhánh: ô trống lấy toàn bộ; tìm tên gọi `catalog.films`;
tìm mã gọi `catalog.film`. Truy vấn tên trả ứng viên đã kiểm matches, sau đó
service lọc `isDeleted` theo checkbox và copy ra `LinkedList<Film>`. Tra mã
vẫn lấy được phim đã xóa, UI tự áp checkbox; chỉ NotFound được đổi thành bảng
rỗng, lỗi khác phải báo. `includeDeleted=true` nghĩa là cả hai trạng thái.

## Phòng: vì sao cần thay kho ghế và relink?

`editRoom` gọi addRoom/updateRoom. Service kiểm tên và, khi sửa, kiểm phòng
chưa có **bất kỳ suất nào**. `prepareSeats` sinh đủ vị trí, ID ghế mới ngay
cả khi kích thước không đổi; kiểm miền ID trước khi chuyển cho RoomStorage.

[Sơ đồ thay phòng–ghế](diagrams/room-change-flow.html) lần đúng
[RoomStorage::save](../src/repositories/RoomStorage.cpp):

1. Copy ghế phòng khác và ghế mới vào `stagedSeats`. Mọi cấp phát cho kho
   mới hoàn tất trước khi sửa phòng/liên kết.
2. Insert/update phòng; nối ghế mới tới `storedRoom`, không giữ địa chỉ
   candidate cục bộ.
3. `tickets.relinkSeats(stagedSeats)` tìm ghế mới **cùng ID** cho từng vé.
4. `seats.replaceWith(stagedSeats)` chuyển list, hash ID và hash phòng cùng
   nhau; ghế cũ được hủy cùng kho tạm. Nối lại ghế tới phòng cùng mã không
   đổi khóa phòng hoặc địa chỉ node Seat trong kho mới.

Phải relink vì **toàn kho ghế** được thay: ghế phòng khác vẫn cùng ID nhưng
đổi địa chỉ. Phòng đang sửa không có suất/vé, nên ghế của phòng đó được thay
an toàn. Hàm này không cứu vé tham chiếu tới một ghế tùy ý đã bị xóa.
Xóa mềm phòng không chạy quy trình này, không đổi bất kỳ ghế nào.

`refreshRooms` lấy bản sao theo checkbox. `refreshRoomSeats` gọi
`catalog.seatMap(roomId)`: chỉ bố trí phòng, chưa xét bán vé.

## Suất chiếu: kiểm cha, thời gian và chồng lịch

`editScreening` gọi `add`: kiểm ID, tra phim/phòng, chặn cha đã xóa, tạo
candidate với nextId, validate rồi insert. `update` kiểm chưa có vé trước;
cho giữ cha cũ đã xóa nhưng không đổi sang cha khác đã xóa, sau đó validate
và update. `deleteScreening` gọi erase sau xác nhận; có vé thì chặn xóa thật.

`validate` gọi `filter("", 0, candidate.auditoriumId(), records)`: hash
roomId → các suất của phòng đó trên **mọi ngày**, không hash khoảng giờ.
Service đổi ngày giờ ra **phút tuyệt đối**, kiểm cùng địa chỉ phòng và bỏ qua
ID đang sửa. Với `until = start + duration + 15`, hai suất
chồng khi `candidateStart < existingUntil && existingStart < candidateUntil`.
Ví dụ phim 120 phút bắt đầu 10:00 giữ phòng đến 12:15: suất 12:15 được, 12:14
bị chặn. Cách so phút xử lý qua nửa đêm; không chỉ tra index ngày bắt đầu.
Code kiểm chồng trước kiểm `candidateStart > clock()`.

`refreshScreenings` gọi `list(...,futureOnly=false)`; tab bán gọi cùng list
với true. Service validate bộ lọc, đọc clock một lần nếu cần, nhờ repository
lọc ngày/phim/phòng rồi bỏ `startTime <= now`. Mã suất được lọc tiếp ở UI.
Không loại suất có cha đã xóa. `endTime` cộng thời lượng, không cộng nghỉ.

## Bán vé và tạo sơ đồ ghế theo suất

`refreshSaleSeats` gọi `tickets.seatMap(screeningId)`. Hàm
`makeRoomSeatMap` gọi `ISeatRepository::listByRoom` để tra hash roomId →
danh sách con trỏ ghế gốc, không quét toàn kho. Mã phòng phải dương; khóa
không tồn tại trả danh sách rỗng. Service vẫn kiểm đúng đối tượng phòng và
đủ sức chứa. Cả màn Bán vé và màn Phòng & ghế dùng chung đường này.
`makeSeatMap` đặt
`SeatStatus{seatId,false}` ở `[rowNumber-1,seatNumber-1]` trong Matrix2D.
TicketService duyệt vé của **đúng suất đang chọn** rồi đánh dấu sold; phát
hiện ghế sai phòng/trùng vé thay vì coi đó là dữ liệu bình thường.

Vì một ghế bán được ở nhiều suất, Seat không có thuộc tính sold. UI giữ dấu
đang chọn riêng; SeatMap là kết quả truy vấn, không phải bảng/entity mới.

Xem [sequence bán vé](diagrams/ticket-sale-sequence.html):

1. Khi bảng suất đổi hoặc bỏ chọn, B1/B2 xóa `SaleTabState`. B2 tra suất gốc
   bằng ID, dựng sơ đồ, rồi lưu con trỏ tới suất và phần tóm tắt. Không lưu
   con trỏ tới bản sao trong bảng hoặc con trỏ tới ghế. Xóa suất đang chọn
   phải bỏ state trước; bộ dữ liệu được nạp trước khi mở cửa sổ.
2. `selectSaleSeat` dùng hàng/cột Qt để hiện tên ghế, kiểm giờ trên suất
   đã lưu và nhớ mã ghế từ ô. Không tra lại suất, ghế hoặc vé; chưa giữ chỗ.
3. `sellTicket` mở hộp xác nhận bằng chi tiết đã hiện, không gọi `preview`.
   Sau khi đồng ý, nếu lựa chọn còn đúng, UI gọi `sell(suất, seatId, true)`.
   Service tra ghế, kiểm phòng/vị trí, lấy clock **một lần**, kiểm suất chưa
   bắt đầu và ghế chưa bán, rồi tạo Ticket với nextId, giá suất và giờ bán đó.
4. Insert thành công trả ID. UI gọi refreshSaleSeats, lookupTicket và cập
   nhật trạng thái chưa lưu. Chưa có thao tác ghi TXT ở bước bán.

`requireAvailable` gọi `ITicketRepository::isSeatSold`: hash screeningId rồi
binary search seatId trong posting vé đã sắp. Repo cũng chặn cặp trùng khi
insert/update; dựng SeatMap lấy `listByScreening`, không lấy toàn bộ vé.
Bước kiểm lại
bảo vệ tính hợp lệ tại lúc bán trong ứng dụng một phiên; không phải cơ chế
đồng bộ cho nhiều tiến trình.

## Tra vé và báo cáo ngày

`refreshRevenue` gọi riêng `revenue(date)` và `listBySaleDate(date,result)`.
Cả hai validate ngày rồi scan `soldAt[0..9]`. Revenue đếm vé/cộng giá đã chốt,
kiểm tràn; list gọi find để dựng chi tiết từng vé khớp. Không có bảng tổng
ngày hoặc cache báo cáo. Không vé thì tổng 0/0 và bảng rỗng.

`lookupTicket` tra ID không phụ thuộc ngày báo cáo hiện tại, lấy ngày bán từ
vé, đổi reportDate, refresh bảng và chọn dòng. `showTicketDetails` gọi find,
đọc tên hiện tại qua association và giá lịch sử trong Ticket.

| Output | Sở hữu và cách dùng |
|---|---|
| `LinkedList<Film/Auditorium>` | Bản sao giá trị; `LinkedList<Screening>` vẫn có con trỏ mượn cha. |
| `SaleDetails` | Const reference tới film/room/screening/seat và string endTime tính tại thời điểm truy vấn. |
| `TicketDetails` | Const Ticket& và SaleDetails; copy vẫn mượn cùng entity. |
| `unique_ptr<SeatMap>` | Sở hữu snapshot ma trận cell có seatId/sold, chỉ số từ 0; lấy lại sau bán. |
| `DailyRevenue` | Giá trị độc lập gồm ticketCount và amount; không tự cập nhật. |

Không giữ reference/chi tiết mượn qua xóa thật, thay hoặc hủy kho; truy vấn
lại sau sửa. Các kết quả này là contract C++ hiện có, không phải DTO qua mạng.

## Lỗi đi về giao diện như thế nào?

[ApplicationError](../src/shared/errors/ApplicationError.h) kế thừa
runtime_error, giữ `code()` và diagnostic `what()`. Service/helper ném lỗi;
GUI catch `std::exception`, `errorText` nhận mã qua dynamic_cast rồi
`errorMessage` switch sang tiếng Việt trong
[ErrorMessages.cpp](../src/gui/ErrorMessages.cpp). Không phân loại bằng chuỗi
what(), không cần controller chuyển tiếp.

| ErrorCode | Khi nào |
|---|---|
| NotFound | Không có bản ghi theo ID; riêng tra mã phim UI cho bảng rỗng. |
| FilmTitleExists / RoomNameExists | Trùng tên, gồm cả bản ghi đã xóa. |
| FilmDurationLocked | Đổi thời lượng phim có suất. |
| FilmReferenced / RoomReferenced | Xóa thật phim / sửa hoặc xóa thật phòng còn suất. |
| DeletedScreeningParent | Tạo hoặc đổi sang cha khác đã xóa. |
| ScreeningOverlap / ScreeningNotFuture | Chồng lịch cùng phòng / giờ bắt đầu không sau hiện tại. |
| ScreeningHasTickets | Sửa/xóa suất có vé. |
| CashConfirmationRequired | Gọi sell mà chưa xác nhận tiền mặt. |
| InvalidScreeningSeat / ScreeningStarted / SeatAlreadySold | Ghế sai phòng/vị trí, suất bắt đầu, hoặc cặp suất–ghế đã bán. |
| WriteFailed | Kho từ chối insert/update. |
| EmptyName / InvalidName / SearchWordTooShort | Tên không hợp lệ hoặc từ tìm dưới 3 codepoint. |
| StorageError / UnexpectedError | Ngữ cảnh file / exception chuẩn còn lại. |

Danh sách đủ 20 mã ở [ErrorCode.h](../src/shared/errors/ErrorCode.h). Lỗi
Storage/Unexpected/WriteFailed kèm diagnostic; lỗi nghiệp vụ dùng thông báo
theo mã. Mở/lưu ưu tiên fallback StorageError cả khi exception có mã khác.
Ngày/UTF-8/tràn số/cấp phát chưa có mã riêng. Nhãn hiển thị PlainText; lỗi
giữ form/phiên, không tự retry bán vé. UI khóa nút không thay validation service.

Trước: [OOP](03-oop-design.md) · [Mục lục](README.md) · Tiếp: [Thuật toán](05-algorithms.md)
