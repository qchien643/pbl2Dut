# 3. Thiết kế OOP và ranh giới phụ thuộc

Trước: [Dữ liệu](02-data.md) · [Mục lục](README.md) · Tiếp: [Luồng xử lý](04-workflows.md)

## Khởi động và phân chia trách nhiệm

[main.cpp](../src/main.cpp) tạo QApplication và CinemaDatabase, gọi
`loadCinemaDatabase`, tạo ba service bằng các kho của database, truyền chúng
vào CinemaWindow rồi chạy `app.exec()`. Đây là nơi lắp dependency; database
và service sống lâu hơn cửa sổ đang sử dụng chúng.

Xem [sơ đồ kiến trúc](diagrams/system-architecture.html) trước khi đọc bảng:

| Thư mục trong src | Trách nhiệm |
|---|---|
| `gui` | Widget/dialog đọc input, gọi service, hiển thị kết quả; ErrorMessages dịch mã lỗi. |
| `services` | CatalogService quản lý danh mục; ScreeningService lịch chiếu; TicketService bán/tra vé và báo cáo. SeatMap là kiểu kết quả. |
| `entities` | Mỗi lớp một `.h/.cpp`; private data, constructor kiểm giá trị nội tại, getter chỉ đọc. |
| `repositories` | Interface và kho RAM: CRUD, ID/index, truy vấn; RoomStorage phối hợp ghi phòng–ghế. |
| `persistence` | CinemaDatabase sở hữu kho và phiên; TextFile parse bảng; EntityFile đổi Row ↔ entity. |
| `shared` | `data_structures`, `hashing`, `errors`, `helpers`; không phụ thuộc Qt. |

Đây là phân tầng thực dụng, không phải n-layer đóng tuyệt đối: UI gọi service
cho nghiệp vụ nhưng gọi CinemaDatabase cho load/save/retryRecovery/isDirty/
directory. Không có controller, HTTP API, SQL engine hoặc lớp DTO chuyển tiếp.
CMake gom core trong `cinema_services`, Qt trong `cinema_gui`; tên folder
không tự cưỡng chế mọi ranh giới phụ thuộc.

## Quan hệ đối tượng và quyền sở hữu

[UML entity](diagrams/entities-uml.html) thể hiện direct association qua
`const Auditorium*` trong Seat, `const Film*/Auditorium*` trong Screening và
`const Screening*/Seat*` trong Ticket. Constructor nhận reference rồi lưu
địa chỉ; `const` ngăn sửa cha qua con trỏ đó, không bảo đảm cha sống mãi.
Film/Room không có danh sách con; service tìm các con qua repository.

Các con trỏ này **không sở hữu**: hủy vé không hủy suất/ghế. Ngược lại,
repository sở hữu list và list sở hữu node chứa entity — quan hệ có vòng đời
gắn với chủ sở hữu. Không gọi mọi con trỏ là aggregation/composition; phải
xét ý nghĩa toàn thể–bộ phận và quyền quản lý vòng đời.

Copy model mặc định sao chép string theo giá trị, nhưng sao chép con trỏ
để cùng tham chiếu cha, không clone cha. Vì vậy cần giữ cha tồn tại hoặc nối
lại con trỏ trước khi hủy/thay kho. Xóa mềm giữ đối tượng nên không làm đứt
liên kết; sửa kích thước phòng dùng quy trình riêng ở chương sau.

## Một nhánh kế thừa, service nhận interface

[UML repository/service](diagrams/repository-service-uml.html) dùng nhánh Film
làm ví dụ. [Repository.h](../src/repositories/Repository.h) có cấu trúc:

```cpp
template <typename T, typename Contract = IRepository<T>>
class Repository : public Contract { /* storage và CRUD chung */ };

class FilmRepository : public Repository<Film, IFilmRepository> { /* index tên */ };
class ScreeningRepository
    : public Repository<Screening, IScreeningRepository> { /* index lọc */ };
```

`IFilmRepository` kế thừa `IRepository<Film>`; `IScreeningRepository` tương tự.
Repository triển khai CRUD qua Contract được chọn, không kế thừa thêm một
interface song song, nên không có diamond. Phòng/ghế dùng Contract mặc định;
TicketRepository dùng `Repository<Ticket, ITicketRepository>`, thêm index
suất–ghế và relink nội bộ; ITicketRepository kế thừa IRepository<Ticket>. Đây là tham số template,
không phải explicit specialization Repository cho từng model.

| Service | Dependency nhận qua constructor |
|---|---|
| CatalogService | `IFilmRepository&`, `IRepository<Auditorium>&`, `IRepository<Seat>&`, `const IScreeningRepository&`, `IRoomStorage&` |
| ScreeningService | `const IFilmRepository&`, `const IRepository<Auditorium>&`, `IScreeningRepository&`, `const IRepository<Ticket>&`, Clock |
| TicketService | `const IRepository<Seat>&`, `const IScreeningRepository&`, `ITicketRepository&`, Clock |

**DI** là truyền các dependency từ ngoài; **DIP** ở đây là service phụ thuộc
interface, implementation thực hiện interface đó. Virtual/override cho phép
gọi đúng implementation qua reference. Clock là function pointer, mặc định
giờ địa phương; test truyền hàm giờ cố định.

Không tuyên bố DIP toàn hệ thống: repository dùng storage cụ thể từ lớp cha,
không inject storage riêng. RoomStorage triển khai IRoomStorage nhưng bên
trong biết các kho thật để thay ghế; CinemaDatabase cũng biết implementation.
[DependencyInjectionTest](../tests/DependencyInjectionTest.cpp) chứng minh
service dùng được kho thay thế mà không sửa service.

## Repository bảo vệ điều gì?

`records_` giữ entity; `index_` giữ ID → địa chỉ entity. `highestId_` là mốc ID
lớn nhất trong phiên; `dirty_` cho biết kho có thay đổi chưa lưu, không tự ghi
đĩa. Repository bảo vệ tính nhất quán lưu trữ, **không kiểm nghiệp vụ/FK**.

| Hàm | Cách thực hiện |
|---|---|
| `findById` | Tra hash trong RAM, trả `const T*` hoặc nullptr; không đọc TXT. |
| `insert` | Kiểm ID dương/trùng; copy vào list, thêm ID → `&record` vào hash. Hash từ chối/ném lỗi thì xóa node vừa thêm; thành công mới tăng mốc ID và dirty. |
| `update` | Cấm đổi ID; tìm node, copy candidate trước rồi swap không ném tại **cùng địa chỉ**. Copy lỗi giữ dữ liệu cũ; thành công bật dirty. |
| `erase` | Gỡ hash rồi hủy node, bật dirty. Service phải kiểm điều kiện xóa trước. |
| `list` | Tạo danh sách con trỏ mượn tạm rồi swap output; lỗi giữ output cũ. |
| `nextId` | Mốc ID + 1, kiểm tràn; xóa không hạ mốc. Mốc không được lưu riêng qua phiên. |
| `isDirty/markSaved` | Đọc trạng thái / đặt false sau nạp hoặc lưu thành công. |
| `replaceWith` | Swap list/hash, giữ mốc ID lớn hơn, bật dirty; kho chuyên biệt đổi cả index/Bloom. |
| `begin/end` | Trả const iterator của `records_`; range-for trên repository duyệt các entity trong list đó. |

Kho cấm copy/move bằng `= delete`: copy mặc định list và hash có thể khiến
con trỏ index của kho mới vẫn hướng về node kho cũ. Rehash chỉ chuyển Entry
chứa con trỏ giữa bucket, không chuyển entity. Thêm/sửa giữ địa chỉ entity
sẵn có; xóa thật/thay/hủy kho có thể làm tham chiếu mượn hết hiệu lực.

`findMutableById` là protected để lớp con nối lại liên kết; không dùng thay
`update` cho sửa thông thường vì sẽ bỏ qua index/dirty. Ticket cho
`friend class TicketRepository` gọi `setSeat` private; TicketRepository cho
RoomStorage gọi `relinkSeats` private. Lớp Repository chung không friend hay
chứa quy định riêng của TicketRepository.

Trước: [Dữ liệu](02-data.md) · [Mục lục](README.md) · Tiếp: [Luồng xử lý](04-workflows.md)
