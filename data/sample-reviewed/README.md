# Bộ dữ liệu chính — sample-reviewed

## Cập nhật theo dự án — 04/12/2026

- Ứng dụng không nhận tham số sẽ mở bộ này, kể cả khi chạy ngoài thư mục gốc.
  `data/demo` chỉ còn là bộ nhỏ tùy chọn; không đổi/xóa bộ cũ hoặc backup.
- `films.txt` và `auditoriums.txt` thêm `is_deleted`; mọi bản ghi ban đầu là `0`.
  Giữ nguyên ID, tên, ghế, lịch chiếu, vé và mốc snapshot; không tự đánh dấu xóa
  hoặc thay ngày giao dịch. Có thể thử xóa mềm trên bản sao của năm TXT.
- Trình sinh phiên bản 4 xuất schema mới. Test tái tạo chỉ so các file do trình
  sinh tạo ra, không so backup phát sinh khi chạy ứng dụng.
- Đây vẫn là snapshot cố định, không tự sinh giao dịch/lịch mới mỗi ngày.
  Lưu và thoát ghi vào năm TXT; metadata/báo cáo snapshot không tự cập nhật.

Mốc **28/11/2026 17:03, giờ Việt Nam**. Đây là một rạp mô phỏng sáu phòng,
có các đợt chiếu mới và chiếu lại; không phải lịch phát hành thật ngoài đời.

```bash
./.build/gui/cinema
```

| Dữ liệu | Số lượng / phạm vi |
|---|---|
| Phim | 1.000 tên duy nhất: 48 tên viết riêng, 952 tên từ danh mục có nguồn |
| Phòng, ghế | 6 phòng, 664 ghế; sức chứa 60, 80, 96, 120, 140, 168 |
| Suất | 2.790, từ 30/08 đến 12/12/2026; 114 phim có suất |
| Vé | 136.463, bán từ 24/08 đến mốc 28/11/2026 17:03 |
| Phân bố bán | 97 ngày, 14 tuần, 4 tháng; ngày cao nhất chỉ chiếm 1,568% |
| Ngày snapshot 28/11 | 30 suất; 1.177 vé bán trong ngày, doanh thu 98.170.000 VND tại mốc chụp |

Không ghép tên gốc với hậu tố/chương/số thứ tự. Danh mục nguồn, thời lượng và
mốc phát hành theo nguồn ở [ghi chú nguồn](../../tools/sample-films-source.md).
Phần tên viết riêng là dữ liệu kiểm thử tiếng Việt/UTF-8, không gọi là phim thật.
Không ép 1.000 phim đều đang chiếu: phần lớn là danh mục lưu trữ.

## Cách xem

- **Phim:** `nguyen trai`, `trai nguyen`, `nguyn trai` tìm bản ghi Nguyễn Trãi;
  chỉ có một tên đầy đủ đó. Không còn các dòng “Nguyễn Trãi — Chương…”.
- **Suất chiếu:** chọn 28/11/2026 để xem ngày snapshot; thay ngày để xem lịch sử/sắp tới.
- **Bán vé:** tại mốc chụp có 384 suất tương lai; 118 có vé đặt trước, 266 chưa bán.
  Giờ chạy thật tiếp tục quyết định suất nào chưa bắt đầu, không đóng băng đồng hồ.
- **Vé và doanh thu:** chọn từng ngày từ 24/08–28/11. Ngày bán không đồng nghĩa
  ngày chiếu: có 55.494 vé mua từ ngày trước. Không dồn vé vào một ngày.

Tối/cuối tuần đông hơn ban ngày; mỗi phim và mỗi ngày có hệ số nhu cầu khác
nhau. Khách thường mua nhóm 1–4 ghế liền nhau. Có một suất lịch sử hết chỗ.
Phân bố đã được Python kiểm tra, xem [phụ lục dữ liệu](../../docs/appendix/README.md).

## Mốc ngày và dữ liệu phụ

Năm TXT dùng schema hiện tại, gồm `is_deleted` cho phim/phòng. Các CSV
`fixtures/` **không được ứng dụng nạp**:

- `film_catalogue.csv`: nguồn tên, thể loại và ngày phát hành theo nguồn nếu có.
- `film_releases.csv`: ngày đầu/cuối **đợt chiếu tại rạp giả lập**, có thể là
  chiếu lại phim cũ; không thay cho ngày nguồn. Mỗi tuần có sáu đợt, dài bốn tuần.
- `screening_bookings.csv`: mở lịch/mở bán trước ngày chiếu bảy ngày, lúc 09:00.
- `users.csv`, `ticket_users.csv`: 12.000 khách giả, liên kết vé/nhóm mua;
  không phải tài khoản đăng nhập hay entity User.

Vé thỏa `mở bán ≤ thời điểm bán < bắt đầu chiếu` và `thời điểm bán ≤ mốc chụp`.
Không trùng ghế/suất, không sai phòng, không chồng lịch phòng, đủ 15 phút nghỉ.
Các giả định sinh dữ liệu không tự trở thành nghiệp vụ mới của service.

## Sinh lại và phân tích

```bash
# Đích phải chưa tồn tại; mặc định lấy đúng giờ Việt Nam lúc chạy.
python3 tools/generate_sample_data.py /tmp/pbl2-sample-new
python3 tests/check_sample_data.py /tmp/pbl2-sample-new
python3 tools/analyze_sample_data.py /tmp/pbl2-sample-new --output .build/data-report-new
./.build/gui/cinema /tmp/pbl2-sample-new
```

Tái tạo đúng snapshot này: thêm `--as-of "2026-11-28 17:03" --seed 20261128`.
Tên lấy từ CSV đã đóng băng trong Git, không cần mạng; không chế thêm tên nếu
xin quá số bản ghi nguồn. Python dùng thư viện chuẩn, không cần pandas.

`data/sample` là bộ cũ được giữ riêng; **sample-reviewed** là bộ mặc định và
snapshot gốc cho các test. Không thay file của một bộ đang mở; muốn giữ kết quả
tái tạo/test nguyên vẹn thì thử sửa trên bản sao năm TXT. Test không sửa bộ chính.
