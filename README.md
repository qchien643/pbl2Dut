# PBL2 — Quản lý rạp chiếu phim

Đồ án OOP và database, viết bằng C++17 và Qt 6 Widgets. Chương trình nạp năm
file TXT vào RAM, thao tác qua giao diện và ghi lại khi **Lưu và thoát**.
Không cần cài DBMS hay kết nối mạng khi sử dụng.
HashTable/Bloom dùng Polynomial prime tự viết trong `src/shared/hashing`.
MurmurHash3 lưu kèm trong [third_party](third_party/murmurhash3/README.md) chỉ để
đối chứng benchmark; không phải cài thêm thư viện hash trên máy thầy.

## 1. Cài công cụ một lần

Ubuntu/Debian:

```bash
sudo apt update
sudo apt install -y git build-essential cmake qt6-base-dev python3
```

Windows: cài [MSYS2](https://www.msys2.org/), mở **MSYS2 UCRT64** và chạy:

```bash
pacman -Syu
pacman -S --needed git mingw-w64-ucrt-x86_64-gcc \
    mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
    mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-python
```

Trên Windows, dùng terminal UCRT64 cho các lệnh bên dưới; file chạy có đuôi
`.exe` (Bash cũng chấp nhận lệnh không ghi đuôi).

## 2. Clone và build lần đầu

```bash
git clone https://github.com/qchien643/pbl2Dut.git
cd pbl2Dut
cmake -S . -B .build/gui -DBUILD_GUI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build .build/gui --parallel 2
ctest --test-dir .build/gui --output-on-failure
```

Riêng MSYS2, thêm `-G Ninja` vào lệnh cấu hình `cmake -S ...`.
Có Qt và Python 3 thì đăng ký **22 bộ test**; thiếu Python thì bớt ba test.
`SampleGenerator` kiểm tra snapshot gốc, không so thư mục backup do ứng dụng
tạo ra. Không xóa backup chỉ để test đạt; xem [kiểm chứng](docs/06-verification.md).

Mọi lệnh trong README chạy tại **thư mục gốc có `CMakeLists.txt`**, không phải
`src/`. Nếu đang ở `src/`, chạy `cd ..` trước.

## 3. Mỗi lần sử dụng

Chỉ mở chương trình, không sửa code:

```bash
./.build/gui/cinema
```

Sau khi sửa code hoặc cập nhật từ Git, đóng ứng dụng đang chạy rồi build lại:

```bash
cmake --build .build/gui --parallel 2
ctest --test-dir .build/gui --output-on-failure
./.build/gui/cinema
```

Không cần cấu hình lại mỗi lần. Nếu đổi máy/compiler, cài thêm Qt hoặc chưa có
`.build/gui`, chạy lại bước cấu hình ở mục 2; không chuyển build cache giữa máy.

## 4. Chọn dữ liệu

Không truyền tham số thì dùng **`data/sample-reviewed`**, bộ dữ liệu chính có
1.000 phim, 6 phòng, 2.790 suất và 136.463 vé. Snapshot ngày **28/11/2026 17:03**,
lịch sử 90 ngày và lịch sắp tới 14 ngày tính từ mốc đó, không tự dời theo ngày chạy.
Phim/phòng có cột `is_deleted`, ban đầu đều chưa xóa. Muốn dùng bộ nhỏ:

```bash
./.build/gui/cinema data/demo
```

Muốn thử chỉnh sửa mà giữ nguyên dữ liệu mẫu, tạo một bản sao (Linux/MSYS2):

```bash
cinema_data_copy=$(mktemp -d /tmp/pbl2-data.XXXXXX)
cp data/sample-reviewed/*.txt "$cinema_data_copy/"
./.build/gui/cinema "$cinema_data_copy"
```

Thư mục dữ liệu phải tồn tại, chứa đủ `films.txt`, `auditoriums.txt`, `seats.txt`,
`screenings.txt`, `tickets.txt`; hoặc rỗng để tạo phiên mới sau khi xác nhận.
**Lưu và thoát sẽ ghi lại bộ dữ liệu đang mở.** Các thư mục `.cms-backup-N`
nằm cạnh TXT là bản phục hồi, không phải build/cache; không tự ý dọn chúng.
Nếu lần lưu trước bị dừng, app xác minh marker và đủ 5 file backup rồi hỏi
khôi phục bản cũ; Hủy không ghi dữ liệu. Nếu bị ngắt ở lần lưu đầu từ rỗng,
hoặc backup thiếu/hỏng, app vẫn chặn mở để xử lý thủ công. Xem [quy trình](docs/02-data.md#ghi-đĩa-và-xử-lý-lỗi).

Tab Bán vé chỉ hiện suất tương lai; bỏ lọc ngày để xem hết suất chưa bắt đầu.
Vé và doanh thu mặc định ngày hôm nay; chọn **28/11/2026** để xem ngày cuối có
giao dịch trong snapshot. Bộ nhỏ `data/demo` có suất ngày `2099-01-01`.
Đối chiếu bộ lớn tại [hướng dẫn dữ liệu](data/sample-reviewed/README.md) và
[phụ lục dữ liệu](docs/appendix/README.md). `data/sample` là
bộ cũ được giữ riêng, không phải bộ mặc định. Khi đã sửa/lưu bộ chính, metadata
và báo cáo snapshot không tự cập nhật; test tái tạo chỉ áp dụng snapshot gốc.

## 5. Một nơi chứa toàn bộ build

```text
.build/                 Được Git bỏ qua; không chứa dữ liệu nghiệp vụ
├── gui/                Release có Qt: cinema, test, benchmark, CMake cache
├── core/               Bản không Qt; chỉ tạo khi cần
└── sanitize/           Bản kiểm tra bộ nhớ; chỉ tạo khi cần
```

Không tạo thêm `build-direct`, `build-sanitize` hoặc build bên trong `src/`.
Không dùng chung một build cache cho cấu hình có Qt và không Qt.
Muốn làm sạch file biên dịch mà giữ cấu hình:

```bash
cmake --build .build/gui --target clean
cmake --build .build/gui --parallel 2
```

Nếu máy không có Qt và chỉ muốn kiểm tra lõi:

```bash
cmake -S . -B .build/core -DBUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build .build/core --parallel 2
ctest --test-dir .build/core --output-on-failure
```

Bản này có 21 test khi có Python và **không tạo file `cinema`**. Cách chạy
sanitizer nằm trong [chương kiểm chứng](docs/06-verification.md).

## 6. Cấu trúc và tài liệu

| Thư mục | Nội dung |
|---|---|
| `src/entities/` | Các entity; mỗi lớp có file riêng |
| `src/repositories/` | Interface, kho RAM và index tìm kiếm |
| `src/services/` | Nghiệp vụ danh mục, suất chiếu, vé và SeatMap |
| `src/persistence/` | Sở hữu kho; nạp/lưu TXT và phục hồi |
| `src/shared/` | Bốn nhóm dùng chung: `data_structures`, `hashing`, `errors`, `helpers` |
| `src/gui/`, `src/main.cpp` | Giao diện Qt, thông báo lỗi và khởi động |
| `data/` | Dữ liệu demo và mẫu lớn |
| `tests/`, `tools/` | Kiểm thử, sinh dữ liệu và benchmark |
| `docs/` | Sáu chương theo luồng đọc; sơ đồ và phụ lục số liệu |

Đọc [sáu chương theo thứ tự](docs/README.md): sản phẩm → dữ liệu → OOP →
luồng xử lý/contract → thuật toán → kiểm chứng/vấn đáp. Sơ đồ đặt trong đúng
chương; số liệu lịch sử ở [phụ lục](docs/appendix/README.md).

## 7. Lỗi thường gặp

| Hiện tượng | Cách xử lý |
|---|---|
| `src does not appear to contain CMakeLists.txt` | Về thư mục gốc rồi chạy lệnh cấu hình ở mục 2 |
| Không có `cinema` | Build `.build/gui` với `BUILD_GUI=ON`; không chạy đường dẫn `./build/cinema` cũ |
| `Could not find Qt6` | Cài `qt6-base-dev` trên Ubuntu hoặc Qt UCRT64 trên MSYS2, rồi cấu hình lại |
| VS Code gạch đỏ include Qt | Build GUI một lần; `.vscode/settings.json` trỏ vào `.build/gui/compile_commands.json`. Sau đó Reload Window |

Kiểm tra liên kết tài liệu: `python3 tests/check_docs.py`.
