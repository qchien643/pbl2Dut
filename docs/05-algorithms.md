# 5. Cấu trúc dữ liệu, hash và index

Trước: [Luồng xử lý](04-workflows.md) · [Mục lục](README.md) · Tiếp: [Kiểm chứng](06-verification.md)

## Cấu trúc nào chứa dữ liệu nào?

| Cấu trúc | Vai trò thực tế |
|---|---|
| [LinkedList](../src/shared/data_structures/LinkedList.h) | Sở hữu entity trong repository; cũng làm chuỗi Entry trong bucket HashTable. |
| [HashTable](../src/shared/data_structures/HashTable.h) | ID → entity*, trigram → posting và các index lọc suất. So key bằng equality khi va chạm. |
| [Matrix2D](../src/shared/data_structures/Matrix2D.h) | Kết quả SeatMap, cell là SeatStatus; không thay kho Seat. |
| [BitArray](../src/shared/data_structures/BitArray.cpp) | Mảng `uint64_t` quản lý bit cho Bloom. |
| [BloomFilter](../src/shared/data_structures/BloomFilter.cpp) | Bộ lọc xác suất trước bước xác nhận trùng tên; không giữ tên gốc. |

HashTable dùng separate chaining, mặc định 8 bucket; đầy thì rehash gấp đôi.
Bucket là `hash(key) % bucketCount`. Rehash copy Entry sang bucket mới rồi
commit; Entry chỉ mượn con trỏ entity nên địa chỉ entity không đổi.

## Một module hash dùng chung

[HashFunction.cpp](../src/shared/hashing/HashFunction.cpp) dùng Polynomial
prime, nhận chuỗi byte và seed mặc định 0, trả `{h1,h2}`:

```text
h1 = seed % 1_000_000_007
h2 = seed % 1_000_000_009
với mỗi unsigned byte:
    h1 = (h1 * 31  + byte + 1) % 1_000_000_007
    h2 = (h2 * 131 + byte + 1) % 1_000_000_009
```

Đây là hai số modulo prime chứa trong hai uint64_t, **không phải** tách một
số 128 bit. DefaultHash cho khóa số dùng Identity (`static_cast<size_t>`);
specialization string dùng h1. Bloom dùng cả hai kết quả, không hash lại k lần.

[DoubleHashing](../src/shared/hashing/DoubleHashing.cpp) nhận m là lũy thừa
hai: `mask=m-1`, vị trí đầu `h1 & mask`, bước `h2 | 1`. Mỗi next trả vị trí
rồi cập nhật `(position+step)&mask`. Bước lẻ cho chu kỳ đầy đủ modulo m;
không đồng nghĩa hai hash độc lập hoặc phân bố hoàn hảo.

Prime được chọn vì dễ giải thích trong môn học, không phải nhanh nhất hay
hash mật mã/chống khóa độc hại; đã thấy lệch low-bit trên corpus nhân tạo.
MurmurHash3 trong third_party chỉ dùng đối chứng benchmark. Không suy FPR
Bloom từ số va chạm của HashTable.

## Tìm tên: ứng viên chưa phải kết quả

Trong [luồng tên phim](diagrams/film-title-flow.html), đọc các hình
[chọn ứng viên](diagrams/film-title-flow.html#search-postings) và
[kiểm khớp, lọc cờ xóa](diagrams/film-title-flow.html#search-matches).
[FilmRepository](../src/repositories/FilmRepository.cpp) dựng index từ
`normalizedTitle` UTF-32 dẫn xuất: đổi hoa/thường, bỏ dấu tiếng Việt, đưa dấu
phân cách về khoảng trắng. `makeTrigrams` lấy ba codepoint liên tiếp trong
từng từ, không băng qua khoảng trắng; sort/unique rồi mã hóa key UTF-8.

[TrigramIndex](../src/repositories/TrigramIndex.h) giữ hash
`trigram → vector<const Film*>` sắp theo ID và `ID → vector<trigram>` để gỡ
posting khi sửa/xóa. Posting không đánh dấu trigram thuộc từ nào.

1. `searchTitle` chuẩn hóa query, `queryWords` tách/sort/unique từ; mỗi từ
   phải có ít nhất 3 codepoint. Query trống hoặc ASCII whitespace lấy list.
2. Với từng từ tìm, **hợp** posting của các trigram; key thiếu được bỏ qua.
   Giữa các từ tìm, **giao** các tập ứng viên.
3. `matches` kiểm mỗi từ tìm khớp ít nhất một từ trong tên chuẩn hóa: chứa
   substring, hoặc sai tối đa một thêm/xóa/thay/đảo hai ký tự cạnh nhau trên
   **nguyên từ** và có trigram chung.
4. Repository trả pointer đã khớp; CatalogService lọc cờ xóa, copy Film rồi
   UI hiển thị tên gốc. Mọi từ phải khớp nhưng không cần đúng thứ tự.

Ví dụ `nguyen` sinh `ngu,guy,uye,yen`; chung một trigram chỉ đủ vào tập ứng
viên. `matches` mới loại tên không khớp thực sự. `nguyen trai`, `trai nguyen`,
`nguy`, `nguyn trai` có thể tìm Nguyễn Trãi. `avatr` khớp avatar do thiếu một
ký tự và còn trigram chung. Không phải tìm kiếm ngữ nghĩa.

Không bảo đảm tìm được mọi lỗi gõ một ký tự: `cat` và `bat` khác một phép
thay nhưng không chung trigram, nên không khớp. Điều kiện này có ngay trong
matcher; bỏ index để scan với cùng matcher cũng không tìm ra cặp đó.

## Kiểm trùng: Bloom rồi xác nhận exact

[Luồng kiểm trùng](diagrams/film-title-flow.html#duplicate) khác fuzzy search;
[hình hash và bit](diagrams/film-title-flow.html#hash-bits) giải thích bên trong Bloom.
Cấu hình tại FilmRepository: `expectedFilmTitles=1000` (n tên phân
biệt dự kiến), `targetFalsePositiveRate=0.01` (p chấp nhận). Độ dài tên ảnh
hưởng thời gian hash, không trực tiếp quyết định m/k.

```text
m_theory = ceil(-n * ln(p) / ln(2)^2) = 9586 bit
m_actual = lũy thừa hai nhỏ nhất >= m_theory = 16384 bit = 2048 byte
k = max(1, round(m_actual/n * ln(2))) = 11
```

Đây là công thức kích thước/tối ưu xấp xỉ của Bloom tiêu chuẩn, không phải
tham số học bằng ML. Phải tính lại k theo m **sau làm tròn**. Constructor
kiểm n>0, p hữu hạn trong (0,1) và tràn kích thước.

BitArray khởi tạo 0; block=`index/64`, mask=`1ULL<<(index%64)`; set dùng OR,
get dùng AND. `add` và `mightContain` hash tên gốc **sau trim**, không hash
tên chuẩn hóa; DoubleHashing sinh k vị trí tại chỗ, không cấp mảng k phần tử.
Có bit 0: chắc chắn không trùng. Đủ bit 1: **có thể** trùng, phải xác nhận:

1. Normalize tên và lấy tất cả trigram. Không có trigram (mọi từ ngắn hơn
   3 ký tự hoặc chỉ dấu câu) thì scan list so tên gốc, loại ID đang sửa.
2. Có trigram nhưng bất kỳ key nào thiếu posting thì không thể trùng exact.
3. Đủ posting thì chỉ duyệt **posting ngắn nhất**, so title gốc chính xác và
   ID khác excludedId. Tên exact phải có mọi trigram, nên không thể nằm
   ngoài posting này. Không cần hợp/giao tập hay chạy fuzzy matches.

Có exact match mới ném FilmTitleExists; không có vẫn cho xét thêm. Vì thế
false positive không từ chối nhầm tên. Tên đã xóa mềm vẫn chiếm tên.

Bloom không xóa từng phần tử hoặc tự resize. Bit được bật **trước** ghi có
thể cấp phát: ghi lỗi/đổi tên/xóa thật có thể dư dấu bit cũ, nhưng không thiếu
bit của tên đang tồn tại. Không clear riêng Bloom khi kho còn dữ liệu.
Nạp mới dựng lại; replaceWith đổi Bloom cùng kho/index. Thêm/đổi quá ngân
sách n làm FPR tăng, không bảo đảm FPR≤p với mọi corpus.

Insert/lookup riêng Bloom là O(L+k), vùng bit O(m), chưa tính xác nhận exact.
[Phụ lục](appendix/README.md) có tốc độ, TP/FP/FN/TN và cách đo lại.

## Lọc suất: chọn posting ngắn nhất rồi kiểm AND

[ScreeningRepository](../src/repositories/ScreeningRepository.cpp) có ba hash:
ngày bắt đầu thành số YYYYMMDD, filmId và auditoriumId; value đều là vector
pointer tới suất. Ngoài ra mỗi kho có hash ID. Không có hash ngày bán, giá,
tên đầy đủ hoặc khoảng thời gian.

`filter` bỏ điều kiện ngày rỗng/ID=0; không điều kiện thì list toàn bộ. Với
điều kiện bật, thiếu một key trả rỗng; đủ key thì duyệt posting ngắn nhất và
kiểm lại mọi điều kiện AND. Service áp futureOnly sau đó. Đây là lọc ngày
**bắt đầu**, không phải ngày bán hay ngày kết thúc; không lọc cờ xóa cha.

Chi phí gần O(tra hash + posting ngắn nhất + output). Posting gần toàn kho
vẫn gần O(N); không có optimizer tự chuyển sang scan. Tìm tên cũng có thể
chậm hơn scan nếu trigram quá phổ biến.

## Ghế theo phòng: một khóa, nhiều ghế

[SeatRepository](../src/repositories/SeatRepository.cpp) giữ hash
`seatId → Seat*` để tra một ghế và `roomId → vector<const Seat*>` để
tra cả phòng. `listByRoom` chỉ duyệt nhóm vừa tra và trả list con trỏ
mượn; không nhân bản Seat. Không cần sort vì hàng/cột của Seat quyết định
vị trí trên ma trận. Chi phí tra kỳ vọng O(1 + S), với S ghế của phòng.

Insert/update khác phòng cấp chỗ trong nhóm trước CRUD, lỗi thì bỏ chỗ đã
chuẩn bị. Update cùng mã phòng giữ khóa và địa chỉ node. Erase gỡ con trỏ
trước khi hủy ghế; `replaceWith` đổi hash phòng cùng list và hash ID.

## Vé theo suất: hash rồi tìm ghế trong posting

[TicketRepository](../src/repositories/TicketRepository.cpp) giữ
`byScreening_: HashTable<EntityId, vector<const Ticket*>>`:
screeningId → vé cùng suất, sắp theo seatId. Pointer trỏ vào node Ticket
thật, không clone vé. [Sơ đồ index vé](diagrams/ticket-sale-sequence.html#ticket-index)
lần riêng đường truy vấn và ghi.

- `isSeatSold`: tra hash suất; thiếu key trả false, có thì lower_bound
  seatId và so bằng. Kỳ vọng O(1 + log V), với V vé trong suất.
- `listByScreening`: copy V pointer vào list kết quả, swap output khi đủ;
  lỗi giữ output cũ. SeatMap dựng bố trí S ghế rồi chỉ đánh dấu V vé:
  kỳ vọng O(S + V) cho phần dựng map, không quét toàn bộ kho ghế hay vé.
- Insert/update từ chối cặp suất–ghế trùng, loại ID chính vé đang sửa.
  Reserve posting trước CRUD; thành công mới gỡ pointer cũ và chèn pointer
  thật đúng thứ tự. Erase gỡ pointer trước hủy node; dọn posting rỗng.
  Vector phải dịch O(V) khi ghi; đánh đổi này phù hợp quy mô một phòng.
- ReplaceWith swap index cùng kho; relinkSeats giữ seatId và địa chỉ Ticket
  nên không cần xây lại index. Báo cáo ngày bán vẫn quét vé, không dùng index này.

Kiểm lịch dùng index phòng của ScreeningRepository để lấy mọi suất cùng
phòng, rồi service so khoảng phút tuyệt đối + 15 phút nghỉ. Không lọc
riêng ngày bắt đầu vì suất hôm trước có thể kéo qua nửa đêm.

## Index đổi cùng dữ liệu như thế nào?

FilmRepository::writeIndexed bật Bloom, nhờ TrigramIndex chuẩn bị metadata/
posting trước CRUD; lỗi rollback phần chuẩn bị, thành công commit con trỏ
bằng swap không cấp phát. ScreeningRepository reserve các posting đổi trước
CRUD rồi commit gỡ/thêm con trỏ, dọn posting rỗng. Thất bại giữ entity,
index, dirty và mốc ID (Bloom có thể dư bit an toàn).

Erase gỡ index phụ trước hủy node; replaceWith chuyển cả index và kho.
Không sửa entity lén qua pointer, vì index sẽ mất đồng bộ.

Trước: [Luồng xử lý](04-workflows.md) · [Mục lục](README.md) · Tiếp: [Kiểm chứng](06-verification.md)
