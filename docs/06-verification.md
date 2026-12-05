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

Có Qt/Python thì đăng ký 19 bộ CTest; tắt GUI bỏ CinemaWindow, thiếu Python
bỏ SampleGenerator/BloomHashComparison. Đây là số bộ test, không số assert;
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
| FR-04/05, BR-T/D04/D05 | ServiceTest: bán/tra vé, trạng thái ghế theo suất/ngày bán; CinemaWindowTest: báo cáo, tra xuyên ngày. |
| FR-06/07, NFR-03–05 | CinemaDatabaseTest: staged load/FK, round-trip, lỗi write/backup/install/archive/restore và retryRecovery. |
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
  -R '^(HashTable|BloomFilter|Repository|Service|DependencyInjection|CinemaDatabase|FilmSearch|Search|ErrorContract)$' \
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
