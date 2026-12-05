"""Inspect a snapshot; emit readable distributions and optional CSV/JSON. Stdlib only."""

import argparse
from collections import Counter, defaultdict
import csv
from datetime import datetime, timedelta
import json
from pathlib import Path
import re
import unicodedata


def read_rows(path, delimiter="|"):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter=delimiter))


def normalize(title):
    return "".join(c for c in unicodedata.normalize("NFD", title.casefold().replace("đ", "d"))
                   if not unicodedata.combining(c))


def inspect(directory, output=None):
    directory = Path(directory)
    manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
    films = {int(row["film_id"]): row for row in read_rows(directory / "films.txt")}
    rooms = {int(row["auditorium_id"]): row for row in read_rows(directory / "auditoriums.txt")}
    shows = {int(row["screening_id"]): row for row in read_rows(directory / "screenings.txt")}
    tickets = read_rows(directory / "tickets.txt")
    if not tickets or not shows:
        raise ValueError("Distribution report requires screenings and tickets")
    snapshot = datetime.fromisoformat(manifest.get("as_of", max(row["sold_at"] for row in tickets)))
    starts = {id_: datetime.fromisoformat(row["start_time"]) for id_, row in shows.items()}
    sold_by_show = Counter(int(row["screening_id"]) for row in tickets)
    capacity = {id_: int(row["row_count"]) * int(row["seats_per_row"]) for id_, row in rooms.items()}
    completed = {id_ for id_, start in starts.items()
                 if start + timedelta(minutes=int(films[int(shows[id_]["film_id"])]["duration_minutes"])) <= snapshot}
    groups = {name: defaultdict(lambda: [0, 0]) for name in ["day", "week", "month", "hour", "weekday"]}
    for row in tickets:
        sold = datetime.fromisoformat(row["sold_at"])
        day = sold.date()
        keys = {"day": day.isoformat(), "week": (day - timedelta(days=day.weekday())).isoformat(),
                "month": day.strftime("%Y-%m"), "hour": sold.hour, "weekday": day.weekday()}
        for kind, key in keys.items():
            groups[kind][key][0] += 1
            groups[kind][key][1] += int(row["unit_price"])
    sale_days = groups["day"]
    roots = Counter(normalize(row["title"].split(" - ")[0]) for row in films.values())
    month_rows = []
    first_sale = min(sale_days)
    for month, (count, revenue) in sorted(groups["month"].items()):
        first = datetime.fromisoformat(month + "-01").date()
        next_month = (first.replace(day=28) + timedelta(days=4)).replace(day=1)
        state = "partial" if first.isoformat() < first_sale or next_month > snapshot.date() else "complete"
        month_rows.append([month, count, revenue, state])
    show_days = Counter(start.date().isoformat() for start in starts.values())
    daily_rows = [[day, count, revenue, show_days[day]] for day, (count, revenue) in sorted(sale_days.items())]
    week_rows = [[week, count, revenue] for week, (count, revenue) in sorted(groups["week"].items())]
    hour_rows = [[hour, count, revenue] for hour, (count, revenue) in sorted(groups["hour"].items())]
    weekday_rows = [[weekday, count, revenue, sum(datetime.fromisoformat(day).weekday() == weekday for day in sale_days)]
                    for weekday, (count, revenue) in sorted(groups["weekday"].items())]
    show_day_rows = [[day, count, sum(sold_by_show[id_] for id_, start in starts.items() if start.date().isoformat() == day)]
                     for day, count in sorted(show_days.items())]
    room_rows = []
    for room_id, room in rooms.items():
        ids = [id_ for id_ in completed if int(shows[id_]["auditorium_id"]) == room_id]
        total_seats = capacity[room_id] * len(ids)
        sold = sum(sold_by_show[id_] for id_ in ids)
        room_rows.append([room_id, room["name"], capacity[room_id], len(ids), sold,
                          round(100 * sold / total_seats, 2) if total_seats else 0])
    occupancy_rows = []
    for label, predicate in [
        ("Mon-Thu", lambda start: start.weekday() < 4),
        ("Fri-Sun", lambda start: start.weekday() >= 4),
        ("Before 15:00", lambda start: start.hour < 15),
        ("From 17:00", lambda start: start.hour >= 17),
    ]:
        ids = [id_ for id_ in completed if predicate(starts[id_])]
        offered = sum(capacity[int(shows[id_]["auditorium_id"])] for id_ in ids)
        sold = sum(sold_by_show[id_] for id_ in ids)
        occupancy_rows.append([label, len(ids), sold, offered, round(100 * sold / offered, 2) if offered else 0])
    film_rows = []
    sold_by_film = Counter()
    for id_, count in sold_by_show.items():
        sold_by_film[int(shows[id_]["film_id"])] += count
    shows_by_film = Counter(int(row["film_id"]) for row in shows.values())
    for film_id, count in sold_by_film.most_common():
        film_rows.append([film_id, films[film_id]["title"], shows_by_film[film_id], count])
    price_counts = Counter(int(row["unit_price"]) for row in tickets)
    warnings = []
    duplicate_names = len(films) - len({normalize(row["title"]) for row in films.values()})
    padded_names = sum(bool(re.search(r" - Chương \d+", row["title"])) for row in films.values())
    largest_day = max(value[0] for value in sale_days.values()) / len(tickets)
    if duplicate_names: warnings.append("Duplicate normalized film names")
    if padded_names: warnings.append("Titles padded with chapter suffixes")
    if len(groups["month"]) < 3: warnings.append("Fewer than three sales months: weak monthly-statistics coverage")
    if largest_day > 0.05: warnings.append("One sale day exceeds 5% of all tickets")
    future_sales = sum(datetime.fromisoformat(row["sold_at"]) > snapshot for row in tickets)
    if future_sales: warnings.append("Tickets sold after the snapshot")
    summary = {
        "as_of": snapshot.strftime("%Y-%m-%d %H:%M"), "films": len(films), "screenings": len(shows), "tickets": len(tickets),
        "duplicate_normalized_titles": duplicate_names, "chapter_suffix_titles": padded_names,
        "distinct_full_title_roots": len(roots), "largest_title_root_count": max(roots.values()),
        "sale_days": len(sale_days), "sale_weeks": len(groups["week"]), "sale_months": len(groups["month"]),
        "largest_day_share_percent": round(100 * largest_day, 3),
        "first_sale": min(sale_days), "last_sale": max(sale_days),
        "today_tickets": sale_days.get(snapshot.date().isoformat(), [0, 0])[0],
        "today_revenue_vnd": sale_days.get(snapshot.date().isoformat(), [0, 0])[1],
        "advance_sale_tickets": sum(row["sold_at"][:10] < shows[int(row["screening_id"])]["start_time"][:10] for row in tickets),
        "future_sales": future_sales,
        "completed_screenings": len(completed), "future_screenings": sum(start > snapshot for start in starts.values()),
        "future_with_tickets": sum(start > snapshot and sold_by_show[id_] > 0 for id_, start in starts.items()),
        "future_without_tickets": sum(start > snapshot and sold_by_show[id_] == 0 for id_, start in starts.items()),
        "sold_out_completed": sum(sold_by_show[id_] == capacity[int(shows[id_]["auditorium_id"])] for id_ in completed),
        "price_distribution": dict(sorted(price_counts.items())), "warnings": warnings,
    }
    if output:
        output = Path(output)
        output.mkdir(parents=True, exist_ok=False)
        exports = {
            "sales-by-day.csv": (["date", "tickets", "revenue_vnd", "screenings_on_date"], daily_rows),
            "sales-by-week.csv": (["week_start", "tickets", "revenue_vnd"], week_rows),
            "sales-by-month.csv": (["month", "tickets", "revenue_vnd", "coverage"], month_rows),
            "sales-by-hour.csv": (["hour", "tickets", "revenue_vnd"], hour_rows),
            "sales-by-weekday.csv": (["weekday_0_mon", "tickets", "revenue_vnd", "observed_days"], weekday_rows),
            "screenings-by-day.csv": (["screening_date", "screenings", "tickets_for_screenings"], show_day_rows),
            "rooms.csv": (["room_id", "room_name", "capacity", "completed_screenings", "tickets", "occupancy_percent"], room_rows),
            "occupancy.csv": (["group", "completed_screenings", "tickets", "seats_offered", "occupancy_percent"], occupancy_rows),
            "films.csv": (["film_id", "title", "screenings", "tickets"], film_rows),
        }
        for filename, (header, records) in exports.items():
            with (output / filename).open("x", encoding="utf-8", newline="") as stream:
                writer = csv.writer(stream, lineterminator="\n")
                writer.writerow(header)
                writer.writerows(records)
        with (output / "summary.json").open("x", encoding="utf-8") as stream:
            json.dump(summary, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    print("\nSales by month (partial months must not be compared to complete months):")
    for row in month_rows: print(*row, sep=" | ")
    print("\nCompleted-show occupancy (not future bookings):")
    for row in occupancy_rows: print(*row, sep=" | ")
    print("\nLargest sale days:")
    for row in sorted(daily_rows, key=lambda row: row[1], reverse=True)[:7]: print(*row[:3], sep=" | ")
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--output", type=Path, help="New directory for distributions; never overwrite reports")
    arguments = parser.parse_args()
    inspect(arguments.directory, arguments.output)
