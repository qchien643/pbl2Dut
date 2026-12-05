"""Generate a cinema snapshot relative to Vietnam time; never overwrite a directory."""

import argparse
from collections import Counter, defaultdict
import csv
from datetime import datetime, time, timedelta, timezone
import json
from pathlib import Path
import random
import unicodedata


FEATURED = """Nguyễn Trãi|Người Nhện|Mắt Biếc|Chuyến Tàu Hoàng Hôn|
Tháng Năm Còn Ở Lại|Tiệm Bánh Bên Sông|Ngôi Nhà Có Hai Cửa Sổ|Mùa Gió Qua Thành Phố|
Đi Qua Những Ngày Mưa|Bức Thư Chưa Gửi|Chuyến Xe Về Biển|Người Giữ Đèn Hải Đăng|
Ngày Bố Trở Về|Lời Hẹn Dưới Tán Bàng|Điều Ước Của Bà|Con Hẻm Không Ngủ|
Mật Mã Trên Tường Đá|Một Nửa Bản Đồ|Những Vì Sao Lạc Lối|Thành Phố Sau Lớp Sương|
Cửa Tiệm Sửa Giấc Mơ|Chúng Ta Của Ngày Mai|Người Khách Ở Phòng Bảy|Đường Đua Cuối Mùa|
Gửi Em Từ Đảo Xa|Mùa Hè Của Cậu Bé Cá Heo|Cuộc Phiêu Lưu Của Sóc Nâu|Bên Kia Rặng Núi|
Bữa Cơm Cuối Tuần|Lần Hẹn Thứ Hai|Người Đưa Thư Mùa Đông|Bí Mật Của Cây Đa|
Tín Hiệu Từ Hành Tinh Lạ|Một Ngày Làm Siêu Nhân|Ga Cuối Của Thanh Xuân|Đêm Trực Cuối Cùng|
Vụ Án Ở Bến Cảng|Người Vẽ Bình Minh|Lời Thì Thầm Của Biển|Dưới Bầu Trời Đà Nẵng|
The Paper Astronaut|A Train Called Tomorrow|Letters from the Lighthouse|Before the Rain Returns|
The Boy Who Saved Summer|A Map of Small Miracles|Dinner with the Moon|The Clockmaker's Daughter""".replace("\n", "").split("|")


def normalize_title(title):
    return "".join(character for character in unicodedata.normalize("NFD", title.casefold().replace("đ", "d"))
                   if not unicodedata.combining(character))


def film_catalogue(count, rng):
    # No generated title combinations: use individually written names and a frozen source catalogue.
    with Path(__file__).with_name("sample_films.csv").open(encoding="utf-8", newline="") as stream:
        source = list(csv.DictReader(stream))
    featured_names = {normalize_title(title) for title in FEATURED}
    source = [row for row in source if normalize_title(row["title"]) not in featured_names]
    if count > len(source) + len(FEATURED):
        raise ValueError(f"Catalogue supports at most {len(source) + len(FEATURED)} films; titles are never padded")
    featured = [{"title": title, "duration_minutes": 90 if i == 0 else rng.randrange(85, 151, 5),
                 "source_release_date": "", "genre": "Fictional sample", "name_source": "handwritten"}
                for i, title in enumerate(FEATURED)]
    return featured + [dict(row, name_source="vega-datasets/movies") for row in rng.sample(source, count - len(FEATURED))]


def local_now():
    return datetime.now(timezone(timedelta(hours=7))).replace(tzinfo=None, second=0, microsecond=0)


def choose_seats(available, rows, columns, size, rng):
    # Prefer middle rows; family/couple purchases occupy adjacent seats in one row.
    while size:
        groups = [(row, column) for row in range(rows) for column in range(columns - size + 1)
                  if all((row, column + offset) in available for offset in range(size))]
        if groups:
            weights = [1 / (1 + abs(row - (rows - 1) / 2) + abs(column - (columns - size) / 2) / 2)
                       for row, column in groups]
            row, column = rng.choices(groups, weights=weights)[0]
            selected = [(row, column + offset) for offset in range(size)]
            available.difference_update(selected)
            return selected
        size -= 1
    return []


def generate(destination, film_count=1000, as_of=None, seed=20261128):
    if not isinstance(film_count, int) or isinstance(film_count, bool) or film_count < 1000:
        raise ValueError("Use at least 1000 films for the archive/search sample")
    if not isinstance(seed, int) or isinstance(seed, bool):
        raise ValueError("Seed must be an integer")
    as_of = local_now() if as_of is None else as_of
    if not isinstance(as_of, datetime) or as_of.tzinfo is not None or not 2000 <= as_of.year <= 9990:
        raise ValueError("Use a local Vietnam datetime with year 2000..9990, without a timezone suffix")
    as_of = as_of.replace(second=0, microsecond=0)
    destination = Path(destination)
    if destination.exists():
        raise FileExistsError(destination)
    rng = random.Random(seed)
    today = as_of.date()
    history_days, future_days = 90, 14
    first_date, last_date = today - timedelta(days=history_days), today + timedelta(days=future_days)
    catalogue = film_catalogue(film_count, rng)
    films = [(i + 1, item["title"], int(item["duration_minutes"])) for i, item in enumerate(catalogue)]

    # Six releases/revivals each Friday, four-week runs; other titles are the archive.
    first_release = first_date - timedelta(days=(first_date.weekday() - 4) % 7, weeks=3)
    release_count = 6 * ((last_date - first_release).days // 7 + 1)
    releases = {}
    runs = {}
    for film_id, _, _ in films:
        original = catalogue[film_id - 1]["source_release_date"]
        release = (first_release + timedelta(weeks=(film_id - 1) // 6) if film_id <= release_count
                   else datetime.fromisoformat(original).date())
        releases[film_id] = release
        runs[film_id] = release + timedelta(days=27)

    layouts = [(6, 10), (8, 10), (8, 12), (10, 12), (10, 14), (12, 14)]
    rooms = [(i + 1, f"Phòng {i + 1:02d}", rows, columns) for i, (rows, columns) in enumerate(layouts)]
    seat_ids = {}
    seats = []
    for room_id, _, rows, columns in rooms:
        for row in range(rows):
            for column in range(columns):
                seat_id = len(seats) + 1
                seats.append((seat_id, room_id, row + 1, column + 1))
                seat_ids[room_id, row, column] = seat_id

    screenings, booking_times = [], {}
    for offset in range(history_days + future_days + 1):
        day = first_date + timedelta(days=offset)
        active = [film_id for film_id in range(1, release_count + 1) if releases[film_id] <= day <= runs[film_id]]
        slots = [570, 735, 900, 1065, 1230] if day.weekday() >= 4 else [660, 840, 1020, 1200]
        choices = Counter()
        for room_id, _, _, _ in rooms:
            previous = None
            for minute in slots:
                eligible = [film_id for film_id in active if film_id != previous]
                weights = [(2 if (day - releases[film_id]).days < 7 else 1)
                           * (1.6 if film_id % 6 == 1 else 1) / (1 + choices[film_id]) for film_id in eligible]
                film_id = rng.choices(eligible, weights=weights)[0]
                choices[film_id] += 1
                previous = film_id
                start = datetime.combine(day, time()) + timedelta(minutes=minute + (room_id - 1) * 5)
                price = 60000 + (20000 if day.weekday() >= 4 else 0) + (10000 if minute >= 1065 else 0)
                if room_id == 6:
                    price += 10000
                screening_id = len(screenings) + 1
                screenings.append((screening_id, film_id, room_id, start, price))
                booking_times[screening_id] = datetime.combine(day - timedelta(days=7), time(9))
    screenings.sort(key=lambda row: row[3])
    # IDs follow schedule creation order; TXT row order need not equal ID order.
    transactions = []
    customer_count = 12000  # A few visits/customer over three months, not daily visits by 1,000 people.
    popularity = {film_id: rng.uniform(0.75, 1.35) for film_id in range(1, release_count + 1)}
    day_demand = {first_date + timedelta(days=offset): rng.uniform(0.85, 1.15)
                  for offset in range(history_days + future_days + 1)}
    for screening_id, film_id, room_id, start, price in screenings:
        rows, columns = layouts[room_id - 1]
        occupancy = 0.25 if start.hour < 15 else 0.50
        occupancy += 0.20 if start.weekday() >= 4 else 0
        occupancy += 0.10 if (start.date() - releases[film_id]).days < 7 else -0.05
        occupancy *= popularity[film_id] * day_demand[start.date()]
        occupancy = max(0.10, min(0.95, occupancy + rng.uniform(-0.12, 0.12)))
        if start.date() == today - timedelta(days=1) and room_id == 1 and start.hour >= 20:
            occupancy = 1.0  # One past sold-out show for checking reporting and seat maps.
        remaining = round(rows * columns * occupancy)
        orders = []
        while remaining:
            size = min(remaining, rng.choices([1, 2, 3, 4], weights=[25, 45, 20, 10])[0])
            remaining -= size
            lead = rng.choices(range(7), weights=[60, 20, 8, 5, 3, 2, 2])[0]
            sale_day = start.date() - timedelta(days=lead)
            opening = datetime.combine(sale_day, time(9))
            closing = min(datetime.combine(sale_day, time(22, 30)), start - timedelta(minutes=5))
            if lead == 0:
                opening = max(opening, start - timedelta(hours=3))
            sold = opening + timedelta(minutes=rng.randint(0, int((closing - opening).total_seconds() // 60)))
            if booking_times[screening_id] <= sold <= as_of:
                customer = rng.randint(1, 500) if rng.random() < 0.20 else rng.randint(1, customer_count)
                orders.append((sold, size, customer))
        available = {(row, column) for row in range(rows) for column in range(columns)}
        for sold, size, customer in sorted(orders):
            while size:
                selected = choose_seats(available, rows, columns, size, rng)
                if not selected:
                    raise RuntimeError("Generated more tickets than available seats")
                for row, column in selected:
                    transactions.append((sold, screening_id, seat_ids[room_id, row, column], price, customer))
                size -= len(selected)
    transactions.sort()
    tickets = [(i + 1, screening, seat, sold.strftime("%Y-%m-%d %H:%M"), price)
               for i, (sold, screening, seat, price, _) in enumerate(transactions)]
    tables = {
        "films.txt": ("film_id|title|duration_minutes|is_deleted", [(*film, 0) for film in films]),
        "auditoriums.txt": ("auditorium_id|name|row_count|seats_per_row|is_deleted", [(*room, 0) for room in rooms]),
        "seats.txt": ("seat_id|auditorium_id|row_number|seat_number", seats),
        "screenings.txt": ("screening_id|film_id|auditorium_id|start_time|ticket_price",
                           [(i, film, room, start.strftime("%Y-%m-%d %H:%M"), price)
                            for i, film, room, start, price in screenings]),
        "tickets.txt": ("ticket_id|screening_id|seat_id|sold_at|unit_price", tickets),
    }
    destination.mkdir(parents=True, exist_ok=False)
    for filename, (header, records) in tables.items():
        with (destination / filename).open("x", encoding="utf-8", newline="") as output:
            output.write(header + "\n")
            for record in records:
                output.write("|".join(map(str, record)) + "\n")

    fixtures = destination / "fixtures"
    fixtures.mkdir()
    extra = {
        "users.csv": (["user_id", "display_name", "email"],
                      [(i, f"Khách mô phỏng {i:05d}", f"guest{i:05d}@example.invalid") for i in range(1, customer_count + 1)]),
        "ticket_users.csv": (["ticket_id", "user_id"],
                             [(i + 1, transaction[4]) for i, transaction in enumerate(transactions)]),
        "film_releases.csv": (["film_id", "release_date", "last_run_date"],
                              [(film_id, releases[film_id].isoformat(), runs[film_id].isoformat()) for film_id, _, _ in films]),
        "film_catalogue.csv": (["film_id", "name_source", "source_release_date", "genre"],
                               [(i + 1, item["name_source"], item["source_release_date"], item["genre"])
                                for i, item in enumerate(catalogue)]),
        "screening_bookings.csv": (["screening_id", "booking_opened_at"],
                                   [(i, booking_times[i].strftime("%Y-%m-%d %H:%M")) for i, *_ in screenings]),
    }
    for filename, (header, records) in extra.items():
        with (fixtures / filename).open("x", encoding="utf-8", newline="") as output:
            writer = csv.writer(output, lineterminator="\n")
            writer.writerow(header)
            writer.writerows(records)

    daily_sales = defaultdict(lambda: {"tickets": 0, "revenue_vnd": 0})
    for _, _, _, sold, price in tickets:
        daily_sales[sold[:10]]["tickets"] += 1
        daily_sales[sold[:10]]["revenue_vnd"] += price
    manifest = {
        "generator": "tools/generate_sample_data.py", "version": 4,
        "as_of": as_of.strftime("%Y-%m-%d %H:%M"), "timezone": "Asia/Ho_Chi_Minh (UTC+07:00)",
        "seed": seed, "deterministic_for_same_arguments": True,
        "history_days": history_days, "future_days": future_days,
        "counts": {name: len(records) for name, (_, records) in tables.items()},
        "fixture_users": customer_count, "fixture_ticket_users": len(tickets),
        "first_screening": screenings[0][3].strftime("%Y-%m-%d %H:%M"),
        "last_screening": screenings[-1][3].strftime("%Y-%m-%d %H:%M"),
        "scheduled_films": len({record[1] for record in screenings}),
        "screenings_by_date": dict(sorted(Counter(record[3].date().isoformat() for record in screenings).items())),
        "sales_by_date": dict(sorted(daily_sales.items())),
        "upcoming_screenings_at_snapshot": sum(record[3] > as_of for record in screenings),
        "note": "Simulation of cinema runs/revivals, not original release claims. Names are handwritten or sourced, never suffix-generated. Fixtures are not application entities. No future sales.",
    }
    with (destination / "manifest.json").open("x", encoding="utf-8") as output:
        json.dump(manifest, output, ensure_ascii=False, indent=2)
        output.write("\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="A new directory; existing data is never overwritten")
    parser.add_argument("--films", type=int, default=1000)
    parser.add_argument("--as-of", type=datetime.fromisoformat, help="Local Vietnam snapshot, e.g. '2026-11-28 16:45'")
    parser.add_argument("--seed", type=int, default=20261128)
    args = parser.parse_args()
    print(json.dumps(generate(args.destination, args.films, args.as_of, args.seed), ensure_ascii=False, indent=2))
