# Nguồn danh mục tên phim

`sample_films.csv` là bản trích đóng băng từ
[Vega Datasets — movies.json](https://raw.githubusercontent.com/vega/vega-datasets/main/data/movies.json),
truy xuất ngày 28/11/2026. SHA-256 file JSON nguồn:
`e63c499759e3b07b49563e036f55290f87feb56def8703ec049ca305ab1523d3`.
Mô tả nguồn: [datapackage](https://github.com/vega/vega-datasets/blob/main/datapackage.json).

Chỉ giữ bốn trường: tên, thời lượng, ngày phát hành theo nguồn, thể loại. Chọn
bản ghi có thời lượng 80–150 phút và ngày đọc được; loại tên trống/ký tự phá
TXT. Gộp tên sau bỏ dấu/hoa thường, giữ ngày sớm nhất khi trùng. Còn 1.141 tên;
bản trích không có doanh thu, đánh giá, nội dung phim hay dữ liệu cá nhân.

Bộ sinh lấy 952 tên từ nguồn này và 48 tên viết riêng ở `FEATURED`. Không nối
hậu tố, số thứ tự hoặc ghép các cụm từ để đủ số lượng. Các số vốn nằm trong
tên gốc như `13 Going On 30` được giữ nguyên. Không gọi phần tên viết riêng là
tác phẩm thật. Dữ liệu nguồn phục vụ đối chiếu, không bảo đảm là ngày phát hành
tại Việt Nam hay đã được kiểm chứng độc lập.

Ngày đợt chiếu tại rạp trong `fixtures/film_releases.csv` là lịch giả lập, có
thể là đợt chiếu lại phim cũ; không thay ngày nguồn trong `film_catalogue.csv`.
Vega lưu ý mỗi dataset có điều kiện nguồn riêng; không suy giấy phép dữ liệu
từ giấy phép package, xem [README nguồn](https://github.com/vega/vega-datasets#readme).
Không cần tải mạng khi chạy bộ sinh: CSV này được lưu trong Git.
