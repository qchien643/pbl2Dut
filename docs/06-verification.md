# 6. Kiểm chứng và chuẩn bị vấn đáp

Trước: [Thuật toán](05-algorithms.md) · [Mục lục](README.md) · [Phụ lục số liệu](appendix/README.md)

## Chạy lại kiểm tra

Chạy tại thư mục gốc có CMakeLists.txt; cách cài Qt và chạy ứng dụng ở
[README dự án](../README.md).

```bash
cmake -S . -B .build/gui -DBUILD_GUI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build .build/gui --parallel 2
ctest --test-dir .build/gui --output-on-failure
python3 tests/check_docs.py
git diff --check
```

Có Qt/Python thì đăng ký 22 bộ CTest; tắt GUI bỏ CinemaWindow, thiếu Python
bỏ SampleGenerator/BloomHashComparison/InterruptedSave. Đây là số bộ test, không số assert;
Release test vẫn bật assert. Qt test chạy offscreen, không thay thế thử chuột
trực tiếp trên desktop.

## Mỗi yêu cầu được kiểm ở đâu?

Các file nằm trong [tests](../tests); bảng nối yêu cầu chương 1 với bằng chứng,
không dùng số benchmark làm tiêu chí test đạt.

| Phần cần kiểm | Test và tình huống |
|---|---|
| FR-01/02, BR-C/D01/D02/D06 | ServiceTest: trùng tên, khóa sửa, xóa mềm; CinemaWindowTest: dialog/checkbox/lỗi. |
| Tìm tên FR-01 | FilmSearchTest/SearchTest: Unicode, lỗi gõ, matches; RepositoryTest: rollback index; SampleData: index=scan. |
| FR-03, BR-S | ServiceTest: chồng lịch, nửa đêm/năm nhuận/tràn, cha đã xóa; RepositoryTest: ba index. |
| FR-04/05, BR-T/D04/D05 | TicketIndexTest: unique cặp và đồng bộ index; ServiceTest: bán/tra vé, trạng thái ghế theo suất/ngày bán; CinemaWindowTest: báo cáo, tra xuyên ngày. |
| FR-06/07, NFR-03–05 | CinemaDatabaseTest: staged load/FK, round-trip, lỗi ghi và retryRecovery; InterruptedSave: kill/restart/recover; CinemaWindowTest: xác nhận phục hồi. |
| DI/DIP | DependencyInjectionTest: kho thay thế, kho từ chối ghi, giữ ID/dirty, clock cố định. |
| Contract lỗi | ErrorContractTest, CinemaWindowTest: đúng mã, không phụ thuộc what(), fallback theo ngữ cảnh. |
| Nền tảng | LinkedListTest, HashTableTest, Matrix2DTest, EntityTest, BloomFilterTest. |
| Corpus/đối chứng | SampleGenerator, SampleData, HashIndex, HashSearch, ScreeningFilter, BloomHashComparison; kiểm đúng, không áp ngưỡng tốc độ. |

`SampleGenerator` tái tạo snapshot cùng seed/mốc; không quét backup runtime.
Sau khi sửa/lưu dữ liệu chính, metadata snapshot không tự cập nhật. Dùng bản
sao khi thử, không xóa backup để test đạt. [Phụ lục](appendix/README.md) ghi
rõ corpus nào dùng cho từng số đo lịch sử.

## Kiểm tra bộ nhớ và giới hạn bằng chứng

```bash
cmake -S . -B .build/sanitize -DBUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer'
cmake --build .build/sanitize --parallel 2
ASAN_OPTIONS=detect_leaks=1 ctest --test-dir .build/sanitize \
  -R '^(HashTable|BloomFilter|Repository|TicketIndex|Service|DependencyInjection|CinemaDatabase|FilmSearch|Search|ErrorContract)$' \
  --output-on-failure
```

Đợt tổ chức docs 04/12/2026: build Qt thành công, CTest **19/19 đạt**;
checker **11 Markdown/8 trang sơ đồ** đạt; `git diff --check` sạch.
Mốc refactor src trước đó có sanitizer 9/9 cho chín bộ trên; đợt docs này
không chạy lại sanitizer.

Đợt rà soát sơ đồ 05/12/2026: tám trang HTML gồm **24 hình**. Giữ quan hệ
ERD/UML, bổ sung giải thích và tách luồng dài thành hình chi tiết: parse Row,
tra FK, tạo node/hash, ghi/rollback, tìm tên/Bloom, thay ghế và bán/tra vé.
Không sửa code nghiệp vụ hoặc số liệu CSV/JSON trong đợt này.

Đã chạy checker liên kết/nhãn SVG và self_check; kiểm geometry riêng từng
SVG để không trộn tọa độ giữa các hình. Render đủ 24 hình ở 1280×720,
kiểm tra cuộn cục bộ ở viewport 390px và chế độ in. Preview dùng font hệ
thống dự phòng, không tải Google Fonts. Không chạy lại build/CTest/sanitizer
cho thay đổi docs này. Kiểm hình không chứng minh mọi nhánh code đúng;
chữ ký, thứ tự thao tác và điều kiện được đối chiếu với các file nguồn dẫn
ngay bên dưới từng hình.

Index=scan dùng chung matcher nên chứng minh đường chọn ứng viên tương
đương, không tự chứng minh matcher đúng; Unicode/typo có assert riêng.
Không cam kết mọi OS/corpus, tốc độ tối thiểu hoặc crash-atomic năm file.

Đợt code 17/12/2026: build Qt Release thành công, **22/22 CTest đạt**;
ASan + UBSan + leak detection **4/4 đạt** cho TicketIndex, Service,
DependencyInjection và CinemaDatabase. Docs checker/self_check đạt; geometry
kiểm riêng 14 hình trong ba trang thay đổi. Render ở 1280×720, kiểm cuộn cục
bộ 390px và chế độ in; preview dùng font hệ thống dự phòng. Tổng hiện có
8 trang/26 hình, giữ sáu chương và không tạo tài liệu tính năng rời.
Test phục hồi kill tiến trình chạy trong CTest Release; không đồng nghĩa
đã kiểm thử mất điện.

## Cải thiện ngày 17/12/2026

| Thay đổi đã triển khai | Bằng chứng |
|---|---|
| Hash screeningId → vector vé sắp seatId; unique cặp suất–ghế tại repo | TicketIndexTest đối chiếu range-for sau insert/update/erase/replaceWith, rehash và lỗi cấp phát; CinemaDatabaseTest kiểm sau load. |
| TicketService nhận ITicketRepository; không scan toàn vé để kiểm ghế/dựng bản đồ | DependencyInjectionTest dùng fake độc lập; ServiceTest giữ validation/giá/giờ và relink. |
| Marker backup hoàn tất, xác minh cả bộ rồi hỏi phục hồi khi mở lại | InterruptedSave kill tiến trình tại 6 checkpoint lưu và 6 checkpoint phục hồi; so byte cả 5 file rồi load/validate. Backup thiếu/hỏng/symlink bị từ chối trước ghi. CinemaWindowTest kiểm Hủy/Đồng ý. |
| Kiểm chồng lịch chỉ lấy posting phòng, trên mọi ngày | ServiceTest: cùng/khác phòng, bỏ chính ID khi sửa, mốc +15 phút, qua nửa đêm. ScreeningFilter đối chiếu index và scan. |
| Benchmark thêm range-for trực tiếp, giữ baseline snapshot cũ | Ba tool kiểm kết quả bằng nhau trước đo, warm-up 5, median 5 batch, đảo thứ tự; đo riêng load/build/CRUD/query. [Số đo mới](appendix/README.md#đối-chứng-trực-tiếp-ngày-17122026). |
| Ghi nhận giới hạn typo có trigram chung | SearchTest và FilmSearchTest: cat/bat không khớp ở cả index và scan; avatr/avatar và substring vẫn khớp. Không thêm fallback. |

Phục hồi chỉ xử lý **tiến trình bị dừng**, không hứa fsync/mất điện hay
multi-writer. Lần lưu đầu từ rỗng hoặc stage không có marker hợp lệ vẫn chặn
để xử lý thủ công. Index vé không bổ sung tính năng hủy/sửa vé trên UI,
không thay schema TXT. Benchmark không dùng ngưỡng tốc độ làm test đạt.

## Tự vấn đáp theo luồng đã học

Không cần học thêm tài liệu tính năng rời. Đi lại sáu chương; ở mỗi bước mở
file, chỉ thuộc tính/hàm, lần một lời gọi thật rồi chỉ test tương ứng.

| Bước | Câu hỏi cần tự trả lời bằng code |
|---|---|
| Dữ liệu → Entity | Con trỏ nào là association? Ai sở hữu đối tượng? Vì sao vẫn cần ID? Đổi thứ tự member có đổi TXT không? |
| Repository → Interface | insert rollback khi nào? update giữ địa chỉ ra sao? Vì sao cấm copy kho? begin/end duyệt list nào? Vì sao không diamond? |
| main → Service | Dependency được tạo/truyền ở đâu? DI khác DIP thế nào? Ranh giới nào vẫn biết implementation? |
| Catalog → RoomStorage | Xóa mềm khác erase thế nào? Phòng có suất bị chặn sửa ở đâu? Vì sao vé phòng khác cũng cần relinkSeats? |
| Screening → Ticket | Vì sao dùng phút/khoảng nửa mở? Preview khác sell thế nào? Ghế đã bán phụ thuộc suất nào? Giá/ngày báo cáo lấy từ đâu? |
| Index → Persistence → UI | Bloom true đã đủ kết luận trùng chưa? Posting ngắn nhất an toàn vì sao? Lưu lỗi giữ gì? Mã lỗi dịch thành tiếng Việt ở đâu? |

Ba bài lần code: thêm phim từ FilmDialog đến Repository::insert; bán ghế B5
từ preview đến báo cáo; mở lại TXT từ Row/FK đến node trong kho. Với mỗi bài,
chỉ rõ lúc nào đổi RAM và lúc nào mới đổi file.

Trước: [Thuật toán](05-algorithms.md) · [Mục lục](README.md) · [Phụ lục số liệu](appendix/README.md)
