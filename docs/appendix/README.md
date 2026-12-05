# Phụ lục — dữ liệu mẫu và số đo

[Mục lục](../README.md) · [Thuật toán hiện tại](../05-algorithms.md) · [Kiểm chứng](../06-verification.md)

Đây là bằng chứng bổ sung, không phải chương cần đọc trước khi hiểu dự án.
CSV/JSON giữ nguyên kết quả gốc. Thời gian đo trước đây **không phải** thời
gian đã đo lại trên bản refactor 04/12/2026.

## Bộ dữ liệu chính

[sample-reviewed](../../data/sample-reviewed/README.md), schema v4, snapshot
**28/11/2026 17:03 UTC+07**: 1.000 phim, 6 phòng, 664 ghế, 2.790 suất và
136.463 vé. v4 thêm `is_deleted=0` cho phim/phòng, giữ nguyên ID/lịch/vé v3.

| Chỉ số | Giá trị snapshot |
|---|---:|
| Nguồn tên/thời lượng | 952 tên nguồn Vega + 48 tên viết riêng |
| Phim có suất | 114 / 1.000 |
| Ngày/tuần/tháng có giao dịch | 97 / 14 / 4 |
| Ngày nhiều vé nhất | 19/09/2026: 2.140 vé, 1,568% tổng |
| Ngày cuối 28/11 | 1.177 vé, 98.170.000 VND |
| Vé mua trước ngày chiếu | 55.494 |
| Suất đã kết thúc / chưa bắt đầu tại mốc | 2.404 / 384 |
| Độ dài tên trung bình | 15,222 codepoint / 15,504 byte |

Vé theo tháng 08/09/10/11: 3.943 / 44.712 / 48.021 / 39.787. Tháng 8 chỉ từ
24/08, tháng 11 tới snapshot, không so như đủ tháng. Lịch/vé/nhu cầu mô phỏng,
không phải doanh thu thực. Ngày bán khác ngày chiếu, lịch không tự dịch theo
ngày máy. `data/sample` là bộ v1 tên ghép, không phải mặc định.

```bash
python3 tests/check_sample_data.py
python3 tools/analyze_sample_data.py data/sample-reviewed --output .build/data-report-new
```

Đích báo cáo phải chưa tồn tại. Script chỉ đọc; sau khi ứng dụng sửa/lưu bộ
chính, metadata snapshot không tự cập nhật. Nguồn tên ở
[sample-films-source.md](../../tools/sample-films-source.md). Báo cáo gốc:
[summary](sample-distribution/summary.json), [ngày](sample-distribution/sales-by-day.csv),
[tuần](sample-distribution/sales-by-week.csv), [tháng](sample-distribution/sales-by-month.csv),
[thứ](sample-distribution/sales-by-weekday.csv), [giờ](sample-distribution/sales-by-hour.csv),
[suất/ngày](sample-distribution/screenings-by-day.csv), [phòng](sample-distribution/rooms.csv),
[phim](sample-distribution/films.csv), [lấp đầy](sample-distribution/occupancy.csv).

## Bloom: đo cả tốc độ và false positive

Số đo **01/12/2026**, GCC 15.2 Release -O3, i5-1135G7; 1.000 tên reviewed,
n=1000/p=.01, m=16384/k=11, bit array 2 KiB. Median 9 batch sau warm-up,
lookup ít nhất 100.000 lần/batch; không gồm TXT/Qt.

| Hash | Insert ns | Tra có ns | Tra không ns | FP / 15.095 tên âm | FPR |
|---|---:|---:|---:|---:|---:|
| Polynomial wrap64 | 90,578 | 79,791 | 45,404 | 7 | 0,0464% |
| Polynomial prime | 128,835 | 121,123 | 113,792 | 5 | 0,0331% |
| MurmurHash3 | 77,506 | 77,476 | 41,175 | 2 | 0,0132% |

Mỗi phương án TP=1000/FN=0, TN=15.095−FP; **FPR=FP/(FP+TN)**. Tên âm
holdout không trùng tên dương: 95 tên nguồn khác + 5.000 tên chỉnh sửa +
10.000 tên ngẫu nhiên. Seed corpus 20261130, seed hash 0. FP ít và tên âm
phần lớn tổng hợp, không đủ để bảo đảm FPR/thứ hạng trên mọi dữ liệu.

Pipeline prime (median 3 lượt): tỷ lệ trùng 0/10/50/100% cho thời gian
Bloom+posting+exact 0,108/0,215/0,572/1,149 µs/query; direct scan
4,206/3,942/3,104/1,952 µs. Xác nhận exact không từ chối nhầm trong corpus.
Baseline scan lúc đo khác snapshot-list hiện tại; không gán số cũ cho code mới.

```bash
cmake --build .build/gui --target BloomFilterBenchmark --parallel 2
python3 tools/bloom_filter_experiment.py \
  --benchmark .build/gui/BloomFilterBenchmark --target-fpr .01 --capacity 1000 \
  --compare-hashes --batches 9 --output-prefix .build/gui/bloom-prime-rerun
```

Chọn prefix chưa tồn tại. Bỏ `--compare-hashes --batches 9` để đo luồng
sản phẩm/repository. Kết quả gốc: [comparison CSV](benchmarks/bloom-prime-comparison-1000.csv)
/ [JSON](benchmarks/bloom-prime-comparison-1000.json),
[repository CSV](benchmarks/bloom-prime-repository-1000.csv)
/ [JSON](benchmarks/bloom-prime-repository-1000.json).

## HashTable: đổi hasher, giữ nguyên bảng

Số đo **01/12/2026**, cùng máy/compiler ở trên, median 9 lượt sau warm-up,
đảo thứ tự hasher, lookup ít nhất 100.000/lượt. Cùng HashTable, 8 bucket ban
đầu và cùng quy tắc rehash. Chuỗi giữ byte UTF-8; số được mã hóa 8 byte
little-endian cho prime/Murmur, tính cả chuyển byte; Identity cast trực tiếp.

| Key/hash | Tra có ns | Tra không ns | Va chạm | Bucket dài nhất |
|---|---:|---:|---:|---:|
| Trigram/prime | 23,29 | 18,14 | 725 | 6 |
| Trigram/Murmur | 23,40 | 17,19 | 755 | 5 |
| ID vé/prime | 151,91 | 91,65 | 116.018 | 10 |
| ID vé/Murmur | 75,77 | 62,60 | 30.098 | 6 |
| ID vé/Identity | 16,39 | 8,18 | 0 | 1 |

Bốn nhóm: 2.048 trigram, 136.463 ID vé, 105 ngày YYYYMMDD, 114 ID phim có
suất. Va chạm = số key − số bucket có dữ liệu, không phải số bản ghi chung
key. Build chỉ đo bảng đếm posting, không vector entity hay TXT/Qt.

Chế độ `--search` đo normalize → hợp/giao posting → matches → list/giải phóng;
13 query đều khớp đối chứng. Prime/Murmur: xây index 3,228/3,246 ms;
`nguyen trai` 1,147/1,121 µs; `the` 21,898/22,140 µs. Giữ Identity cho số,
prime cho chuỗi vì tính dễ giải thích, không kết luận một hash luôn nhanh hơn.

```bash
cmake --build .build/gui --target HashIndexBenchmark --parallel 2
./.build/gui/HashIndexBenchmark data/sample-reviewed 9
./.build/gui/HashIndexBenchmark data/sample-reviewed 9 --search
```

[CSV key](benchmarks/hash-index-prime.csv) · [CSV tìm đầy đủ](benchmarks/hash-search-prime.csv).
Không pin CPU/tắt turbo, không đo peak RSS, không thử dữ liệu cố ý gây va chạm.

## Tìm tên và lọc suất: số đo lịch sử v1

Hai benchmark này đo **28/11/2026**, GCC 15.2 Release, i5-1135G7, trước
prime/refactor. Corpus v1 không phải sample-reviewed hiện tại. Cả hai kiểm
kết quả index=scan trước khi đo, không tính TXT/Qt hoặc copy model của service.

Tìm tên dùng cùng matches/normalizedTitle, gồm normalize, ứng viên/matches,
list và chuyển/sort ID. Warm-up 5, trung bình 1.000 lần cho 1.000 phim,
200 lần cho 10.000 phim:

| Phim | Query | Kết quả | Index µs | Scan µs |
|---:|---|---:|---:|---:|
| 1.000 | nguyen trai | 50 | 7,273 | 44,475 |
| 1.000 | chuong | 982 | 89,136 | 70,824 |
| 10.000 | nguyen trai | 500 | 86,614 | 914,322 |
| 10.000 | chuong | 9.982 | 2.510,655 | 2.342,172 |

Lọc suất dùng cùng predicate AND, median 5 batch, warm-up 5; tính tạo/duyệt/
hủy kết quả, đảo thứ tự đo:

| Suất | Điều kiện | Ứng viên | Index µs | Scan µs |
|---:|---|---:|---:|---:|
| 2.000 | Ngày | 60 | 1,635 | 9,173 |
| 2.000 | Ngày+phim+phòng | 2 | 0,143 | 7,263 |
| 100.000 | Ngày | 200 | 5,496 | 1.519,918 |
| 100.000 | Ngày+phim+phòng | 100 | 0,409 | 1.493,991 |
| 100.000 | Không lọc | 100.000 | 4.412,244 | 4.345,867 |

Posting phổ biến có thể chậm hơn scan; không có optimizer tự chọn. Không lọc
suất thì hai đường đều list. Scan hiện có bước snapshot list O(N), số cũ
chưa gồm thay đổi này. Ba posting suất tốn tối thiểu 3×N×sizeof(pointer),
chưa tính vector/hash/allocator; không phải số đo RAM thực.

```bash
cmake --build .build/gui --target FilmSearchBenchmark ScreeningFilterBenchmark --parallel 2
./.build/gui/FilmSearchBenchmark data/sample-reviewed 1000
./.build/gui/ScreeningFilterBenchmark data/sample-reviewed 1000
./.build/gui/ScreeningFilterBenchmark --synthetic 100000 100
```

Lệnh dùng reviewed đo bộ mới, không tái tạo bảng v1. CSV gốc:
[tên 1.000](benchmarks/film-search-1000.csv), [tên 10.000](benchmarks/film-search-10000.csv),
[suất 2.000](benchmarks/screening-filter-2000.csv),
[suất 100.000](benchmarks/screening-filter-100000.csv).

## Nhận diện các file thử nghiệm cũ

Không xóa hoặc sửa số liệu cũ để trông như cấu hình hiện hành. JSON tương
ứng chứa cấu hình/corpus/seed/hash dữ liệu khi phép đo đó có cung cấp.

| Tên trong benchmarks/ | Phiên bản/phạm vi |
|---|---|
| `hash-index-reviewed`, `hash-search-reviewed` | Polynomial wrap64 trước prime, 01/12. |
| `bloom-filter-1000` | Thử std::hash/grid m/k; không phải cấu hình sản phẩm. |
| `bloom-filter-murmur3-1000` | Bloom Murmur m=16384/k=11. |
| `bloom-filter-repository-1000` | Pipeline repository ở phiên bản Murmur. |
| `bloom-hash-comparison-1000` | So wrap/prime/Murmur; xem thuật toán trong JSON. |
| `bloom-prime-*`, `hash-*-prime` | Phiên bản prime đã tích hợp, số đo 01/12. |

[Mục lục](../README.md) · [Thuật toán hiện tại](../05-algorithms.md) · [Kiểm chứng](../06-verification.md)
