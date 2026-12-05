# MurmurHash3

Hai file `MurmurHash3.h/.cpp` lấy từ bản gốc của Austin Appleby:

- Nguồn: https://github.com/aappleby/smhasher/tree/07bb4de10a63e8cc2e1724865454eba635742383/src
- Revision cố định: `07bb4de10a63e8cc2e1724865454eba635742383`.
- Giấy phép: public domain; giữ thông báo tác giả trong cả hai file nguồn.

Chỉnh cục bộ duy nhất: thêm `string.h` và đổi hai hàm đọc word `getblock32/64`
sang `memcpy`, đổi byte order trên GCC/Clang big-endian. Không thay thuật toán;
tránh đọc sai căn chỉnh và vi phạm aliasing khi truyền một lát chuỗi bất kỳ.

CMake build thành thư viện tĩnh `murmurhash3`; không cần cài thư viện hệ thống
hoặc tải mạng khi build. Chỉ `BloomFilterBenchmark` và `HashIndexBenchmark`
liên kết thư viện qua `tools/MurmurBenchmarkHash.h`; ứng dụng dùng Polynomial prime.
Hàm gốc nhận độ dài kiểu `int`; wrapper benchmark
từ chối chuỗi lớn hơn `INT_MAX` byte và xử lý `string_view` rỗng có con trỏ null.

Kiểm tra: `ctest --test-dir .build/gui -R '^(BloomHashComparison|HashIndex)$' --output-on-failure`.
