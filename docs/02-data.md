# 2. Dữ liệu: từ bảng TXT đến đối tượng trong RAM

Trước: [Sản phẩm](01-product.md) · [Mục lục](README.md) · Tiếp: [OOP](03-oop-design.md)

## Năm bảng và các ràng buộc

Mở [ERD](diagrams/data-erd.html) để xem PK/FK và bội số. Mỗi bản ghi con bắt
buộc có đúng một cha ở mỗi FK; một cha có thể có 0 đến nhiều con.

| File | Các cột theo thứ tự ghi |
|---|---|
| `films.txt` | `film_id` PK, `title`, `duration_minutes`, `is_deleted` |
| `auditoriums.txt` | `auditorium_id` PK, `name`, `row_count`, `seats_per_row`, `is_deleted` |
| `seats.txt` | `seat_id` PK, `auditorium_id` FK, `row_number`, `seat_number` |
| `screenings.txt` | `screening_id` PK, `film_id` FK, `auditorium_id` FK, `start_time`, `ticket_price` |
| `tickets.txt` | `ticket_id` PK, `screening_id` FK, `seat_id` FK, `sold_at`, `unit_price` |

ID, số đếm và tiền dùng số nguyên 64 bit. ID/thời lượng/kích thước/vị trí/giá
phải dương; tiền là VND nguyên, tính toán phải kiểm tràn. Ngày giờ có dạng
`YYYY-MM-DD HH:MM`, năm 0001–9999, giờ địa phương chính xác đến phút.

Ghế duy nhất theo `(auditorium_id,row_number,seat_number)`, nằm trong phòng
và đủ hình chữ nhật. Vé duy nhất theo `(screening_id,seat_id)`; ghế phải cùng
phòng với suất và `sold_at < start_time`. TXT không tự thực thi PK/FK/UNIQUE:
constructor kiểm giá trị nội tại, repository chặn ID/cặp suất–ghế trùng,
service kiểm nghiệp vụ, database kiểm bộ dữ liệu và liên kết khi nạp/lưu.

Không chép tên phim/phòng vào vé; mỗi PK xác định các thuộc tính còn lại.
Lược đồ hướng tới 3NF trong phạm vi đồ án. `unit_price` là giá lịch sử cần
lưu riêng, không suy lại từ giá suất. `normalizedTitle`, index, Bloom, sức
chứa, giờ kết thúc, trạng thái đã bán và tổng ngày đều là dữ liệu dẫn xuất.

## Đối tượng nằm ở đâu?

Repository sở hữu `LinkedList<T>`; mỗi node chứa **giá trị T**. Hash ID lưu
`ID → T*`, chỉ trỏ tới đối tượng trong node, không tạo thêm đối tượng thứ hai.
EntityFile tạo một biến cục bộ rồi `insert` sao chép nó vào node. Biến cục bộ
bị hủy không làm mất bản sao trong kho.

FK trong RAM là con trỏ không sở hữu: Seat trỏ Auditorium, Screening trỏ
Film/Auditorium, Ticket trỏ Screening/Seat. Ví dụ đọc `auditorium_id=2`:
`readSeat` gọi `rooms.findById(2)`, kiểm tồn tại rồi truyền `*room` vào
constructor Seat. Seat giữ địa chỉ phòng đó. Khi ghi, `auditoriumId()` lấy ID
từ phòng đang trỏ tới, không ghi địa chỉ RAM.

ID vẫn cần để nhận diện qua các phiên, nối FK từ TXT và lưu lựa chọn widget.
Địa chỉ RAM chỉ có ý nghĩa trong phiên. [UML entity](diagrams/entities-uml.html)
và [chương 3](03-oop-design.md) giải thích quyền sở hữu/vòng đời.

## Đọc một dòng TXT

[TextFile.cpp](../src/persistence/TextFile.cpp) đọc UTF-8, nhận BOM/CRLF; dấu
`|` ngăn cột, một dòng một bản ghi, không quoting/escape. Vì vậy tên không
được chứa `|` hoặc ký tự điều khiển.

Header được đối chiếu **theo tên**; có thể đổi thứ tự cột nếu đổi dữ liệu
tương ứng. Cột lạ/trùng/thiếu hoặc sai số trường đều bị từ chối.
`readTable` trả `vector<Row>`, mỗi Row là map tên cột sang chuỗi.
[EntityFile.cpp](../src/persistence/EntityFile.cpp) có các hàm `read*/write*`
riêng từng model: lấy `row.at(tên_cột)`, chuyển kiểu, nối FK, gọi constructor.

Ví dụ với header `seat_id|auditorium_id|row_number|seat_number`, dòng
`9|2|1|3` thành ghế ID 9, phòng 2, hàng 1, ghế 3. Writer quy định header và
thứ tự xuất các getter. Đổi thứ tự member trong `.h` **không** đổi parser;
đổi schema phải sửa reader/writer, fixture và test. Hiện không có Mapping.h,
ModelMapping hay reflection. Header phim/phòng cũ thiếu `is_deleted` vẫn
được đọc thành false; khi ghi luôn xuất cột này bằng 0/1.

## Nạp cả bộ dữ liệu

[Các sơ đồ nạp/lưu và tra index](diagrams/txt-lifecycle.html) đi cùng quy trình sau trong
[CinemaDatabase.cpp](../src/persistence/CinemaDatabase.cpp):

1. `load` kiểm thư mục, năm file thường và dấu vết `.cms-save`. Thiếu một
   phần bộ file hoặc có stage chưa xử lý thì báo lỗi. Thư mục không file cần
   xác nhận tạo phiên rỗng; có backup thì không âm thầm coi là dữ liệu mới.
2. Tạo `CinemaDatabase staged`, nạp **Film → Auditorium → Seat → Screening →
   Ticket**. Cha được tạo trong kho trước khi reader tra ID để nối con.
3. Mỗi `insert` tạo node sở hữu và index. Row/biến tạm có thể hủy; các con
   trỏ quan hệ đều hướng tới đối tượng trong kho staged, không phải biến tạm.
4. `staged.validate` kiểm giá trị, PK/FK, con trỏ đúng bản ghi trong kho, đủ
   ghế/vị trí duy nhất và các ràng buộc vé ở trên.
5. `replaceWith` chuyển các kho cùng index sang database đích; node không bị
   sao chép sang địa chỉ khác. `markSaved` rồi đặt phiên sẵn sàng sử dụng.

Lỗi trước commit không cài dữ liệu một phần. Nạp lịch sử không áp mọi quy
tắc tạo/sửa: không bắt suất cũ phải ở tương lai, cha phải chưa xóa, hoặc kiểm
lại toàn bộ trùng tên/chồng lịch theo chính sách thao tác hiện tại.

## Ghi đĩa và xử lý lỗi

Thêm/sửa/bán chỉ đổi RAM. `save` kiểm phiên sẵn sàng, trạng thái phục hồi,
validate RAM và số file bên ngoài trước khi tạo `.cms-save/{new,old}`.

1. Ghi và đóng đủ năm file mới trong `new`, gồm cả bản ghi xóa mềm.
2. Sao lưu đủ năm file cũ vào `old`, ghi/đóng `backup-ready.tmp`, rồi rename
   thành `backup-ready` trước khi cài. Marker chứa `pbl2-backup-v1\n`;
   phiên khởi tạo rỗng không có bộ cũ nên không tạo marker.
3. Rename lần lượt file mới sang file gốc, đếm số file đã cài.
4. Rename stage thành `.cms-backup-N`, sau đó `markSaved`.

Nếu lỗi, rollback **chỉ các file đã cài**, tiếp tục thử phục hồi dù một lần
restore lỗi. Giữ RAM/stage và ném exception; UI không đóng hoặc đánh dấu đã
lưu. Nếu rollback thất bại, phiên bật yêu cầu phục hồi.

Trong cùng phiên, `retryRecovery` khôi phục đủ bộ `old` (hoặc bỏ file mới của
phiên rỗng). Thành công mới bỏ cờ; lần save sau dọn stage thuộc phiên rồi thử
lại. `.cms-backup-N` là dữ liệu phục hồi, không phải cache.

Khi mở lại, `canRecoverInterruptedSave` chỉ cho phục hồi nếu marker đúng,
`old` đủ năm file thường, parser/constructor/FK/validate đều đạt và các đích
không phải symlink. GUI hỏi **Khôi phục bản trước lần lưu / Hủy mở**; hủy
không ghi. `recoverInterruptedSave` kiểm lại rồi copy từng old → new → file
gốc, giữ old nguyên vẹn để có thể lặp lại nếu bị ngắt lần nữa. So từng byte
cả năm file với old, archive stage rồi mới load phiên sử dụng. Lỗi giữ stage
và chặn mở. Không chọn đại một `.cms-backup-N` hoặc nạp bộ gốc đang trộn.

Lần lưu đầu từ rỗng bị ngắt, stage cũ không marker, backup hỏng/thiếu cần xử lý
thủ công; không suy đoán trạng thái từ việc chỉ thấy đủ năm tên file.

Cách này có staging/rollback nhưng **không cam kết** crash-atomic năm file,
fsync hay nhiều tiến trình cùng sửa. Kiểm tra số file cũng không phát hiện
mọi chỉnh sửa ngoài ứng dụng. [Chương 6](06-verification.md) nêu test lỗi lưu.

Trước: [Sản phẩm](01-product.md) · [Mục lục](README.md) · Tiếp: [OOP](03-oop-design.md)
