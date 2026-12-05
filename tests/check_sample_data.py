"""Run with python3 tests/check_sample_data.py [snapshot-directory]. Stdlib only."""

from collections import Counter, defaultdict
from contextlib import redirect_stdout
import csv
from datetime import date, datetime, timedelta
import json
import io
from pathlib import Path
import runpy
import sys
import tempfile
import unicodedata

ROOT = Path(__file__).resolve().parents[1]


def rows(path, delimiter="|"):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter=delimiter))


def check(sample):
    manifest = json.loads((sample / "manifest.json").read_text(encoding="utf-8"))
    assert manifest["version"] == 4
    snapshot = datetime.fromisoformat(manifest["as_of"])
    tables = {}
    for filename, count in manifest["counts"].items():
        records = rows(sample / filename)
        assert len(records) == count and records
        primary = next(iter(records[0]))
        assert len({record[primary] for record in records}) == count
        tables[filename] = records
    films = {int(row["film_id"]): row for row in tables["films.txt"]}
    normalized = {unicodedata.normalize("NFD", row["title"].casefold()).replace("đ", "d") for row in films.values()}
    normalized = {"".join(character for character in title if not unicodedata.combining(character)) for title in normalized}
    assert len(films) >= 1000 and len(normalized) == len(films)
    assert all(" - Chương " not in film["title"] for film in films.values())
    assert len({film["title"].split()[0] for film in films.values()}) >= 35
    rooms = {int(row["auditorium_id"]): row for row in tables["auditoriums.txt"]}
    assert list(tables["films.txt"][0]) == ["film_id", "title", "duration_minutes", "is_deleted"]
    assert list(tables["auditoriums.txt"][0]) == ["auditorium_id", "name", "row_count", "seats_per_row", "is_deleted"]
    assert all(film["is_deleted"] == "0" for film in films.values())
    assert all(room["is_deleted"] == "0" for room in rooms.values())
    seats = {int(row["seat_id"]): row for row in tables["seats.txt"]}
    assert len(rooms) == 6 and len({(room["row_count"], room["seats_per_row"]) for room in rooms.values()}) >= 4
    coordinates = set()
    for seat in seats.values():
        room_id = int(seat["auditorium_id"])
        room = rooms[room_id]
        row, column = int(seat["row_number"]), int(seat["seat_number"])
        assert 1 <= row <= int(room["row_count"]) and 1 <= column <= int(room["seats_per_row"])
        coordinates.add((room_id, row, column))
    assert len(coordinates) == len(seats) == sum(int(room["row_count"]) * int(room["seats_per_row"]) for room in rooms.values())

    releases = {int(row["film_id"]): row for row in rows(sample / "fixtures/film_releases.csv", ",")}
    catalogue = {int(row["film_id"]): row for row in rows(sample / "fixtures/film_catalogue.csv", ",")}
    with (ROOT / "tools/sample_films.csv").open(encoding="utf-8", newline="") as stream:
        sourced = {row["title"]: row for row in csv.DictReader(stream)}
    assert sum(row["name_source"] == "handwritten" for row in catalogue.values()) == 48
    for film_id, film in films.items():
        if catalogue[film_id]["name_source"] != "handwritten":
            original = sourced[film["title"]]
            assert film["duration_minutes"] == original["duration_minutes"]
            assert catalogue[film_id]["source_release_date"] == original["source_release_date"]
    bookings = {int(row["screening_id"]): datetime.fromisoformat(row["booking_opened_at"])
                for row in rows(sample / "fixtures/screening_bookings.csv", ",")}
    screenings = {int(row["screening_id"]): row for row in tables["screenings.txt"]}
    starts, ends = {}, {}
    by_room, by_day = defaultdict(list), Counter()
    for screening_id, screening in screenings.items():
        film_id = int(screening["film_id"])
        film, release = films[film_id], releases[film_id]
        start = datetime.fromisoformat(screening["start_time"])
        end = start + timedelta(minutes=int(film["duration_minutes"]) + 15)
        assert date.fromisoformat(release["release_date"]) <= start.date() <= date.fromisoformat(release["last_run_date"])
        if catalogue[film_id]["source_release_date"]:
            assert date.fromisoformat(catalogue[film_id]["source_release_date"]) <= date.fromisoformat(release["release_date"])
        assert 9 <= start.hour <= 21 and end <= datetime.combine(start.date() + timedelta(days=1), datetime.min.time())
        assert bookings[screening_id] < start
        starts[screening_id], ends[screening_id] = start, end
        by_room[int(screening["auditorium_id"])].append((start, end))
        by_day[start.date().isoformat()] += 1
    for room_id, intervals in by_room.items():
        assert room_id in rooms
        intervals.sort()
        assert all(previous[1] <= following[0] for previous, following in zip(intervals, intervals[1:]))
    assert manifest["history_days"] == 90 and manifest["future_days"] == 14
    assert min(starts.values()).date() == snapshot.date() - timedelta(days=manifest["history_days"])
    assert max(starts.values()).date() == snapshot.date() + timedelta(days=manifest["future_days"])
    assert len(by_day) == 105 and len(set(by_day.values())) > 1
    assert dict(sorted(by_day.items())) == manifest["screenings_by_date"]
    assert sum(start > snapshot for start in starts.values()) == manifest["upcoming_screenings_at_snapshot"]
    assert len({screening["film_id"] for screening in screenings.values()}) < 150
    assert any(start <= snapshot for start in starts.values()) and any(start > snapshot for start in starts.values())

    sales, sold_seats, occupancy = defaultdict(lambda: {"tickets": 0, "revenue_vnd": 0}), set(), Counter()
    previous_sale = datetime.min
    for ticket in tables["tickets.txt"]:
        screening_id, seat_id = int(ticket["screening_id"]), int(ticket["seat_id"])
        screening, seat = screenings[screening_id], seats[seat_id]
        sold = datetime.fromisoformat(ticket["sold_at"])
        assert bookings[screening_id] <= sold < starts[screening_id] and sold <= snapshot
        assert 9 <= sold.hour <= 22 and previous_sale <= sold
        assert seat["auditorium_id"] == screening["auditorium_id"]
        assert int(ticket["unit_price"]) == int(screening["ticket_price"]) > 0
        assert (screening_id, seat_id) not in sold_seats
        sold_seats.add((screening_id, seat_id))
        occupancy[screening_id] += 1
        sales[sold.date().isoformat()]["tickets"] += 1
        sales[sold.date().isoformat()]["revenue_vnd"] += int(ticket["unit_price"])
        previous_sale = sold
    assert dict(sorted(sales.items())) == manifest["sales_by_date"]
    assert len(sales) >= 90 and len({value["tickets"] for value in sales.values()}) >= 30
    assert len({day[:7] for day in sales}) >= 3
    assert max(value["tickets"] for value in sales.values()) / len(tables["tickets.txt"]) < 0.05
    if snapshot.hour >= 10:
        assert sales[snapshot.date().isoformat()]["tickets"] > 0
    assert any(occupancy[id_] > 0 for id_, start in starts.items() if start > snapshot)
    assert any(occupancy[id_] == 0 for id_, start in starts.items() if start > snapshot)
    assert any(occupancy[id_] == int(rooms[int(screening["auditorium_id"])]["row_count"])
               * int(rooms[int(screening["auditorium_id"])]["seats_per_row"])
               for id_, screening in screenings.items() if starts[id_] < snapshot)
    assert len({ticket["sold_at"][:10] for ticket in tables["tickets.txt"]}) > 1
    assert any(ticket["sold_at"][:10] != screenings[int(ticket["screening_id"])]["start_time"][:10]
               for ticket in tables["tickets.txt"])
    users = rows(sample / "fixtures/users.csv", ",")
    purchases = rows(sample / "fixtures/ticket_users.csv", ",")
    user_ids = {row["user_id"] for row in users}
    ticket_ids = {row["ticket_id"] for row in tables["tickets.txt"]}
    assert len(users) == len(user_ids) == manifest["fixture_users"]
    assert len(purchases) == len(ticket_ids) == manifest["fixture_ticket_users"]
    assert {row["ticket_id"] for row in purchases} == ticket_ids
    assert all(row["user_id"] in user_ids for row in purchases)
    assert all(row["email"].endswith("@example.invalid") for row in users)
    return manifest


def main():
    sample = Path(sys.argv[1]) if len(sys.argv) == 2 else ROOT / "data/sample-reviewed"
    manifest = check(sample)
    generate = runpy.run_path(str(ROOT / "tools/generate_sample_data.py"))["generate"]
    snapshot = datetime.fromisoformat(manifest["as_of"])
    with tempfile.TemporaryDirectory(prefix="pbl2-generator-test-") as temporary:
        inspect = runpy.run_path(str(ROOT / "tools/analyze_sample_data.py"))["inspect"]
        with redirect_stdout(io.StringIO()):
            report = inspect(sample, Path(temporary) / "report")
        assert not report["warnings"] and report["future_sales"] == 0
        assert report["tickets"] == manifest["counts"]["tickets.txt"]
        monthly = rows(Path(temporary) / "report/sales-by-month.csv", ",")
        assert sum(int(row["tickets"]) for row in monthly) == report["tickets"]
        assert sum(int(row["revenue_vnd"]) for row in monthly) == sum(value["revenue_vnd"] for value in manifest["sales_by_date"].values())
        destination = Path(temporary) / "sample"
        generate(destination, manifest["counts"]["films.txt"], snapshot, manifest["seed"])
        # Runtime backups are not generator outputs; compare only generated files.
        for generated in destination.rglob("*"):
            if generated.is_file():
                source = sample / generated.relative_to(destination)
                assert source.read_bytes() == generated.read_bytes(), source
        before = (destination / "films.txt").read_bytes()
        try:
            generate(destination, as_of=snapshot)
        except FileExistsError:
            pass
        else:
            raise AssertionError("Generator overwrote existing data")
        assert (destination / "films.txt").read_bytes() == before
        for count in [0, -1, 999, True]:
            invalid = Path(temporary) / "invalid"
            try:
                generate(invalid, count, snapshot)
            except ValueError:
                pass
            else:
                raise AssertionError("Generator accepted invalid size")
            assert not invalid.exists()
    print("OK: soft-delete schema, diverse titles, schedules, sales history, reproducibility (excluding runtime backups), no-overwrite")


if __name__ == "__main__":
    main()
