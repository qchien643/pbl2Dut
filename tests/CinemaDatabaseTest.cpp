#ifdef NDEBUG
#undef NDEBUG
#endif

#include "persistence/CinemaDatabase.h"
#include "persistence/EntityFile.h"
#include "persistence/TextFile.h"
#include "services/CatalogService.h"
#include "services/ScreeningService.h"
#include "services/TicketService.h"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <new>
#include <sstream>
#include <type_traits>

namespace fs = std::filesystem;

int allocationsBeforeFailure = -1;

void* operator new(std::size_t size) {
    if (allocationsBeforeFailure == 0) {
        allocationsBeforeFailure = -1; // One-shot failure lets error reporting/rollback run.
        throw std::bad_alloc();
    }
    if (allocationsBeforeFailure > 0) {
        --allocationsBeforeFailure;
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* memory) noexcept { ::operator delete(memory); }
void operator delete[](void* memory, std::size_t) noexcept { ::operator delete(memory); }

struct CinemaDatabaseTestAccess {
    static void hook(CinemaDatabase& data, void (*callback)(const char*, std::size_t)) {
        data.beforeFileStep_ = callback;
    }
};

struct TemporaryDirectory {
    fs::path path;
    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 1000; ++attempt) {
            path = fs::temp_directory_path() / ("pbl2-data-test-" + std::to_string(stamp)
                                               + "-" + std::to_string(attempt));
            if (fs::create_directory(path)) {
                return;
            }
        }
        throw std::runtime_error("Cannot create unique test directory");
    }
    ~TemporaryDirectory() {
        std::error_code error;
        fs::remove_all(path, error); // Only this test's exclusively created directory.
    }
};

std::string read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write(const fs::path& path, const std::string& value) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << value;
    output.close();
    assert(output);
}

template <typename Function>
void expectError(Function action, const std::string& message) {
    bool threw = false;
    try {
        action();
    } catch (const std::exception& error) {
        threw = true;
        if (std::string(error.what()).find(message) == std::string::npos) {
            std::cerr << "Expected: " << message << "\nActual: " << error.what() << '\n';
            assert(false);
        }
    }
    assert(threw);
}

std::string fixedClock() { return "2020-01-01 10:00"; }

void populate(CinemaDatabase& data) {
    assert(data.load(true) == CinemaDatabase::LoadResult::Loaded);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService schedule(data.films, data.rooms, data.screenings, data.tickets, fixedClock);
    TicketService sales(data.seats, data.screenings, data.tickets, fixedClock);
    assert(catalog.addFilm(u8"Phim Vi\u1ec7t", 120) == 1);
    assert(catalog.addRoom(u8"Ph\u00f2ng 1", 2, 2) == 1);
    assert(catalog.addRoom("Room 2", 1, 1) == 2);
    assert(schedule.add(1, 1, "2020-01-02 23:00", 80000) == 1);
    assert(schedule.add(1, 1, "2020-01-03 01:15", 90000) == 2);
    assert(sales.sell(1, 1, true) == 1);
}

void assertOriginal(const CinemaDatabase& data) {
    assert(data.isReady() && !data.isDirty());
    assert(data.films.size() == 1 && data.films.findById(1)->title() == u8"Phim Vi\u1ec7t");
    assert(data.films.titleExistsExact(u8"Phim Vi\u1ec7t"));
    assert(!data.films.titleExistsExact(u8"Phim Vi\u1ec7t", 1));
    assert(data.rooms.size() == 2 && data.seats.size() == 5);
    assert(data.screenings.size() == 2 && data.tickets.size() == 1);
    assert(data.seats.findById(4)->rowNumber() == 2);
    LinkedList<const Seat*> indexedSeats;
    data.seats.listByRoom(1, indexedSeats);
    assert(indexedSeats.size() == 4);
    for (const Seat* seat : indexedSeats) {
        assert(seat == data.seats.findById(seat->id()) && seat->auditoriumId() == 1);
    }
    data.seats.listByRoom(2, indexedSeats);
    assert(indexedSeats.size() == 1 && *indexedSeats.begin() == data.seats.findById(5));
    assert(data.tickets.findById(1)->unitPrice() == 80000);
    assert(data.tickets.nextId() == 2);
    assert(data.tickets.isSeatSold(1, 1) && !data.tickets.isSeatSold(2, 1));
    const Seat* seat = data.seats.findById(1);
    const Screening* screening = data.screenings.findById(1);
    const Ticket* ticket = data.tickets.findById(1);
    assert(&seat->auditorium() == data.rooms.findById(1));
    assert(&screening->film() == data.films.findById(1));
    assert(&screening->auditorium() == data.rooms.findById(1));
    assert(&ticket->screening() == screening && &ticket->seat() == seat);
}

void testEmptyAndRoundTrip() { // FR-DATA-07/10, SAT-08/16.
    TemporaryDirectory directory;
    CinemaDatabase data(directory.path);
    expectError([&] { data.save(); }, "before saving");
    assert(data.load() == CinemaDatabase::LoadResult::NeedsEmptyConfirmation);
    assert(!data.isReady() && fs::is_empty(directory.path));
    populate(data);
    assert(data.isDirty() && fs::is_empty(directory.path));
    data.save();
    assertOriginal(data);
    CinemaDatabase reloaded(directory.path);
    reloaded.load(); // Historical screenings are valid; no comparison against today's clock.
    assertOriginal(reloaded);
    expectError([&] { reloaded.load(); }, "fresh");
    CatalogService catalog(reloaded.films, reloaded.rooms, reloaded.seats,
                           reloaded.screenings, reloaded.roomStorage);
    catalog.updateFilm(1, "New title", 120);
    catalog.eraseRoom(2);
    catalog.addFilm("New film", 90);
    const auto oldText = read(directory.path / "films.txt");
    assert(oldText.find("New title") == std::string::npos);
    reloaded.save();
    assert(read(directory.path / ".cms-backup-2" / "old" / "films.txt") == oldText);
    CinemaDatabase next(directory.path);
    next.load();
    assert(next.films.size() == 2 && next.films.findById(1)->title() == "New title");
    assert(next.films.titleExistsExact("New title") && next.films.titleExistsExact("New film"));
    assert(!next.films.titleExistsExact(u8"Phim Vi\u1ec7t"));
    LinkedList<const Film*> indexedFilms;
    next.films.searchTitle("new title", indexedFilms);
    assert(indexedFilms.size() == 1 && (*indexedFilms.begin())->id() == 1);
    LinkedList<const Screening*> indexedScreenings;
    next.screenings.filter("2020-01-02", 1, 1, indexedScreenings);
    assert(indexedScreenings.size() == 1 && *indexedScreenings.begin() == next.screenings.findById(1));
    next.screenings.filter("2020-01-03", 1, 1, indexedScreenings);
    assert(indexedScreenings.size() == 1 && *indexedScreenings.begin() == next.screenings.findById(2));
    assert(next.rooms.size() == 1 && next.seats.size() == 4 && !next.seats.findById(5));
    assert(next.films.nextId() == 3 && next.seats.nextId() == 5);
    const auto unchanged = read(directory.path / "tickets.txt");
    next.save(); // Full rewrite even when isDirty() is false.
    assert(read(directory.path / "tickets.txt") == unchanged);
    assert(fs::exists(directory.path / ".cms-backup-3"));

    TemporaryDirectory emptyDirectory;
    CinemaDatabase empty(emptyDirectory.path);
    empty.load(true);
    empty.save();
    CinemaDatabase emptyAgain(emptyDirectory.path);
    assert(emptyAgain.load() == CinemaDatabase::LoadResult::Loaded);
    assert(emptyAgain.isReady() && emptyAgain.films.empty() && !emptyAgain.isDirty());
}

void testBadInput() { // FR-DATA-04, SAT-13/14.
    struct BadInput {
        const char* file;
        const char* body;
        const char* message;
    };
    const BadInput cases[] = {
        {"films.txt", "", "films.txt:1"},
        {"films.txt", "wrong\n", "Incorrect header"},
        {"films.txt", "film_id|title\n", "Incorrect header"},
        {"films.txt", "film_id|title|duration_minutes|extra\n", "Incorrect header"},
        {"films.txt", "film_id|title|title\n", "duplicate column"},
        {"films.txt", "film_id|title|unknown\n", "unknown"},
        {"films.txt", "film_id|title|duration_minutes\n1|Film|120\n1|Other|90\n", "films.txt:3"},
        {"films.txt", "film_id|title|duration_minutes\n1|Film|120junk\n", "films.txt:2"},
        {"films.txt", "film_id|title|duration_minutes\n1|Film|9223372036854775808\n", "int64"},
        {"films.txt", "film_id|title|duration_minutes\n1|Film\n", "field count"},
        {"films.txt", "film_id|title|duration_minutes\n1|Film|120|extra\n", "field count"},
        {"films.txt", "film_id|title|duration_minutes\n\n", "films.txt:2"},
        {"films.txt", "film_id|title|duration_minutes\n1|Bad\xc0\xaf|120\n", "UTF-8"},
        {"films.txt", "film_id|title|duration_minutes\n1|Bad\xed\xa0\x80|120\n", "UTF-8"},
        {"films.txt", "film_id|title|duration_minutes\n1|Bad\xf4\x90\x80\x80|120\n", "UTF-8"},
        {"auditoriums.txt", "auditorium_id|name|row_count|seats_per_row\n1|Room|0|2\n", "positive"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|99|1|1\n", "seats.txt:2"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|bad|1|1\n", "int64"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|0|1|1\n", "positive"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|1|3|1\n", "out-of-range"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|1|1|1\n2|1|1|1\n", "Duplicate room"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|1|1|1\n", "complete rectangular"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|1|1|1\n", "auditoriums.txt:2"},
        {"seats.txt", "seat_id|auditorium_id|row_number|seat_number\n1|1|1|1\n2|99|1|2\n", "seats.txt:3"},
        {"screenings.txt", "screening_id|film_id|auditorium_id|start_time|ticket_price\n1|99|1|2020-01-02 23:00|80000\n", "screenings.txt:2"},
        {"screenings.txt", "screening_id|film_id|auditorium_id|start_time|ticket_price\n1|1|99|2020-01-02 23:00|80000\n", "screenings.txt:2"},
        {"screenings.txt", "screening_id|film_id|auditorium_id|start_time|ticket_price\n1|1|1|2020-02-30 23:00|80000\n", "Day"},
        {"screenings.txt", "screening_id|film_id|auditorium_id|start_time|ticket_price\n1|1|1|2020-01-02 23:00|80000\n2|1|99|2020-01-03 01:15|80000\n", "screenings.txt:3"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|1|2020-01-02 23:00|80000\n", "before screening"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|1|2020-01-03 00:00|80000\n", "before screening"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|99|1|2020-01-01 10:00|80000\n", "missing"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|99|2020-01-01 10:00|80000\n", "missing"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|5|2020-01-01 10:00|80000\n", "wrong room"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|1|2020-01-01 10:00|80000\n2|1|1|2020-01-01 11:00|80000\n", "Duplicate screening-seat"},
        {"tickets.txt", "ticket_id|screening_id|seat_id|sold_at|unit_price\n1|1|1|2020-01-01 10:00|80000\n2|1|1|2020-01-01 11:00|80000\n", "tickets.txt:3"},
    };
    for (const auto& test : cases) {
        TemporaryDirectory directory;
        CinemaDatabase original(directory.path);
        populate(original);
        original.save();
        write(directory.path / test.file, test.body);
        CinemaDatabase data(directory.path);
        expectError([&] { data.load(true); }, test.message);
        assert(!data.isReady() && !data.isDirty());
        assert(data.films.empty() && data.rooms.empty() && data.seats.empty());
        assert(!data.films.titleExistsExact(u8"Phim Vi\u1ec7t"));
        assert(data.screenings.empty() && data.tickets.empty());
        assert(data.films.nextId() == 1 && data.tickets.nextId() == 1);
        expectError([&] { data.save(); }, "before saving");
        assert(read(directory.path / test.file) == test.body);
    }
}

void testSchedulingRulesBelongToService() {
    TemporaryDirectory directory;
    CinemaDatabase data(directory.path);
    populate(data);
    data.save();
    ScreeningService schedule(data.films, data.rooms, data.screenings, data.tickets, fixedClock);
    expectError([&] { schedule.add(1, 1, "2020-01-03 01:14", 90000); }, "overlaps");
    assert(data.screenings.size() == 2 && !data.isDirty());

    // Deliberately bypass the service to prove persistence does not enforce scheduling rules.
    assert(data.screenings.insert(Screening(3, *data.films.findById(1), *data.rooms.findById(1),
                                             "2020-01-03 01:14", 90000)));
    data.save();
    CinemaDatabase reloaded(directory.path);
    assert(reloaded.load() == CinemaDatabase::LoadResult::Loaded);
    assert(reloaded.screenings.size() == 3);
    assert(reloaded.screenings.findById(3)->startTime() == "2020-01-03 01:14");
}

void testNamedRowsAndEntityFile() {
    TemporaryDirectory directory;
    CinemaDatabase original(directory.path);
    populate(original);
    original.save();
    const char* names[] = {"films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt"};
    std::string canonical[5];
    for (std::size_t i = 0; i < 5; ++i) {
        canonical[i] = read(directory.path / names[i]);
    }

    // Input column order is independent of the explicit constructor calls.
    write(directory.path / "films.txt",
          u8"duration_minutes|title|film_id\n120|Phim Vi\u1ec7t|1\n");
    write(directory.path / "auditoriums.txt",
          u8"seats_per_row|row_count|name|auditorium_id\n"
          u8"2|2|Ph\u00f2ng 1|1\n1|1|Room 2|2\n");
    write(directory.path / "seats.txt",
          "seat_number|seat_id|row_number|auditorium_id\n"
          "1|1|1|1\n2|2|1|1\n1|3|2|1\n2|4|2|1\n1|5|1|2\n");
    write(directory.path / "screenings.txt",
          "ticket_price|start_time|auditorium_id|film_id|screening_id\n"
          "80000|2020-01-02 23:00|1|1|1\n90000|2020-01-03 01:15|1|1|2\n");
    write(directory.path / "tickets.txt",
          "unit_price|sold_at|seat_id|screening_id|ticket_id\n"
          "80000|2020-01-01 10:00|1|1|1\n");
    CinemaDatabase reordered(directory.path);
    reordered.load();
    assertOriginal(reordered);
    assert(reordered.seats.findById(2)->rowNumber() == 1);
    assert(reordered.seats.findById(2)->seatNumber() == 2);
    assert(reordered.screenings.findById(2)->ticketPrice() == 90000);
    assert(reordered.screenings.findById(2)->startTime() == "2020-01-03 01:15");
    reordered.save();
    for (std::size_t i = 0; i < 5; ++i) {
        assert(read(directory.path / names[i]) == canonical[i]);
    }
    CinemaDatabase reloaded(directory.path);
    reloaded.load();
    assertOriginal(reloaded);

    // Conversion borrows the stored room; text rows do not own any model objects.
    fileio::Row fields{{"seat_number", "2"}, {"seat_id", "20"},
                                {"auditorium_id", "1"}, {"row_number", "1"}};
    const Seat seat = fileio::readSeat(fields, reloaded.rooms);
    assert(seat.id() == 20 && &seat.auditorium() == reloaded.rooms.findById(1));
    assert(seat.rowNumber() == 1 && seat.seatNumber() == 2);
    std::ostringstream row;
    fileio::writeSeat(row, seat);
    assert(row.str() == "20|1|1|2\n");
    fields["auditorium_id"] = "99";
    expectError([&] { fileio::readSeat(fields, reloaded.rooms); }, "missing");

    const std::vector<fileio::Row> rows = fileio::readTable(
        directory.path / "seats.txt", fileio::seatHeader);
    assert(rows.size() == 5 && rows[1].at("seat_number") == "2");
    assert(rows[1].at("auditorium_id") == "1");
    fields.erase("row_number");
    fields["auditorium_id"] = "1";
    bool missingColumn = false;
    try { fileio::readSeat(fields, reloaded.rooms); }
    catch (const std::out_of_range&) { missingColumn = true; }
    assert(missingColumn);
}

void testSoftDeletePersistence() {
    TemporaryDirectory directory;
    CinemaDatabase data(directory.path);
    populate(data);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    catalog.softDeleteFilm(1);
    catalog.softDeleteRoom(1);
    data.save();
    assert(read(directory.path / "films.txt").find("is_deleted\n") != std::string::npos);
    CinemaDatabase reopened(directory.path);
    reopened.load();
    assertOriginal(reopened);
    assert(reopened.films.findById(1)->isDeleted() && reopened.rooms.findById(1)->isDeleted());
    assert(!reopened.rooms.findById(2)->isDeleted());
    // Reordered new columns and mixed old/new tables must both load.
    write(directory.path / "films.txt",
          u8"is_deleted|title|film_id|duration_minutes\n1|Phim Việt|1|120\n");
    CinemaDatabase reordered(directory.path);
    reordered.load();
    assert(reordered.films.findById(1)->isDeleted());
    write(directory.path / "auditoriums.txt",
          u8"seats_per_row|name|auditorium_id|row_count\n2|Phòng 1|1|2\n1|Room 2|2|1\n");
    CinemaDatabase mixed(directory.path);
    mixed.load();
    assert(mixed.films.findById(1)->isDeleted() && !mixed.rooms.findById(1)->isDeleted());
    write(directory.path / "films.txt", u8"film_id|title|duration_minutes\n1|Phim Việt|120\n");
    write(directory.path / "auditoriums.txt",
          u8"is_deleted|seats_per_row|name|auditorium_id|row_count\n1|2|Phòng 1|1|2\n0|1|Room 2|2|1\n");
    CinemaDatabase reverseMixed(directory.path);
    reverseMixed.load();
    assert(!reverseMixed.films.findById(1)->isDeleted() && reverseMixed.rooms.findById(1)->isDeleted());
    reverseMixed.save();
    CinemaDatabase invalid(directory.path);
    for (const std::string flag : {"", "true", "01", "-1", "2", " 1", "1 "}) {
        write(directory.path / "films.txt",
              "film_id|title|duration_minutes|is_deleted\n1|Film|120|" + flag + "\n");
        expectError([&] { invalid.load(); }, "is_deleted must be 0 or 1");
        assert(invalid.films.empty() && invalid.rooms.empty() && !invalid.isReady());
    }
    write(directory.path / "films.txt", u8"film_id|title|duration_minutes\n1|Phim Việt|120\n");
    for (const std::string flag : {"", "true", "01", "-1", "2", " 1", "1 "}) {
        write(directory.path / "auditoriums.txt",
              "auditorium_id|name|row_count|seats_per_row|is_deleted\n1|Room|2|2|" + flag + "\n");
        expectError([&] { invalid.load(); }, "is_deleted must be 0 or 1");
        assert(invalid.films.empty() && invalid.rooms.empty() && !invalid.isReady());
    }
    for (const std::string header : {"is_deleted|title|duration_minutes",
                                      "film_id|title|is_deleted|is_deleted",
                                      "film_id|title|duration_minutes|is_deleted|extra"}) {
        write(directory.path / "films.txt", header + "\n");
        expectError([&] { invalid.load(); }, "Incorrect header");
    }

    TemporaryDirectory empty;
    CinemaDatabase blank(empty.path);
    blank.load(true);
    blank.save();
    CinemaDatabase modernEmpty(empty.path);
    modernEmpty.load();
    write(empty.path / "films.txt", "duration_minutes|film_id|title\n");
    CinemaDatabase legacyEmpty(empty.path);
    legacyEmpty.load();
    assert(legacyEmpty.films.empty() && legacyEmpty.rooms.empty() && !legacyEmpty.isDirty());
}

void testFileSetAndEncoding() {
    TemporaryDirectory directory;
    CinemaDatabase original(directory.path);
    populate(original);
    original.save();
    const auto films = read(directory.path / "films.txt");
    std::string windows = "\xef\xbb\xbf";
    for (char character : films) {
        windows += character == '\n' ? "\r\n" : std::string(1, character);
    }
    windows.erase(windows.size() - 2); // A final newline is optional.
    write(directory.path / "films.txt", windows);
    CinemaDatabase crlf(directory.path);
    crlf.load();
    assertOriginal(crlf);
    crlf.save();
    assert(read(directory.path / "films.txt") == films);
    fs::rename(directory.path / "films.txt", directory.path / "hidden.txt");
    CinemaDatabase missing(directory.path);
    expectError([&] { missing.load(true); }, "Incomplete");
    fs::create_directory(directory.path / "films.txt");
    expectError([&] { missing.load(); }, "regular file");
    fs::remove(directory.path / "films.txt");
    fs::create_symlink(directory.path / "hidden.txt", directory.path / "films.txt");
    expectError([&] { missing.load(); }, "symlink");
    fs::remove(directory.path / "films.txt");
    fs::rename(directory.path / "hidden.txt", directory.path / "films.txt");
    fs::create_directory(directory.path / ".cms-save");
    expectError([&] { missing.load(); }, "Unfinished");

    TemporaryDirectory empty;
    fs::create_directory(empty.path / ".cms-backup-1");
    CinemaDatabase history(empty.path);
    expectError([&] { history.load(true); }, "backups exist");
    CinemaDatabase absent(empty.path / "absent");
    expectError([&] { absent.load(true); }, "must exist");
}

const char* failurePhase = "";
std::size_t failureIndex = 0;
bool failRestore = false;
bool failAllocation = false;
void failFileStep(const char* phase, std::size_t index) {
    if ((std::string(phase) == failurePhase && index == failureIndex)
        || (failRestore && std::string(phase) == "restore" && index == 0)) {
        if (failAllocation) {
            throw std::bad_alloc();
        }
        throw std::runtime_error("Injected filesystem failure");
    }
}

void testSaveFailures() { // FR-DATA-08/09, SAT-15 (storage half).
    const char* names[] = {"films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt"};
    for (bool firstSave : {false, true}) {
        for (const char* phase : {"write", "backup", "install", "archive"}) {
            if (firstSave && std::string(phase) == "backup") {
                continue;
            }
            for (std::size_t index = 0; index < (std::string(phase) == "archive" ? 1u : 5u); ++index) {
                TemporaryDirectory directory;
                CinemaDatabase data(directory.path);
                populate(data);
                std::string before[5];
                if (!firstSave) {
                    data.save();
                    for (std::size_t i = 0; i < 5; ++i) {
                        before[i] = read(directory.path / names[i]);
                    }
                }
                CatalogService catalog(data.films, data.rooms, data.seats,
                                       data.screenings, data.roomStorage);
                catalog.updateFilm(1, "Changed", 120);
                catalog.softDeleteFilm(1);
                catalog.softDeleteRoom(1);
                failurePhase = phase;
                failureIndex = index;
                CinemaDatabaseTestAccess::hook(data, failFileStep);
                expectError([&] { data.save(); }, "disk state restored");
                assert(data.isReady() && data.isDirty() && !data.needsManualRecovery());
                assert(data.films.findById(1)->title() == "Changed" && data.tickets.size() == 1);
                assert(data.films.findById(1)->isDeleted() && data.rooms.findById(1)->isDeleted());
                assert(fs::exists(directory.path / ".cms-save"));
                for (std::size_t i = 0; i < 5; ++i) {
                    if (firstSave) {
                        assert(!fs::exists(directory.path / names[i]));
                    } else {
                        assert(read(directory.path / names[i]) == before[i]);
                        if (std::string(phase) == "install" || std::string(phase) == "archive") {
                            assert(read(directory.path / ".cms-save" / "old" / names[i]) == before[i]);
                        }
                    }
                }
                CinemaDatabase reopening(directory.path);
                expectError([&] { reopening.load(true); }, "Unfinished");
                CinemaDatabaseTestAccess::hook(data, nullptr);
                data.save();
                assert(!data.isDirty() && !fs::exists(directory.path / ".cms-save"));
                CinemaDatabase saved(directory.path);
                saved.load();
                assert(saved.films.findById(1)->title() == "Changed");
                assert(saved.films.findById(1)->isDeleted() && saved.rooms.findById(1)->isDeleted());
            }
        }
    }
}

void testFailedRecoveryAndValidation() {
    TemporaryDirectory directory;
    CinemaDatabase data(directory.path);
    populate(data);
    data.save();
    const auto original = read(directory.path / "films.txt");
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    catalog.updateFilm(1, "Changed", 120);
    failurePhase = "install";
    failureIndex = 2;
    failRestore = true;
    CinemaDatabaseTestAccess::hook(data, failFileStep);
    expectError([&] { data.save(); }, "ROLLBACK FAILED");
    failRestore = false;
    assert(data.isDirty() && data.needsManualRecovery());
    assert(read(directory.path / ".cms-save" / "old" / "films.txt") == original);
    CinemaDatabaseTestAccess::hook(data, nullptr);
    expectError([&] { data.save(); }, "manual recovery");
    CinemaDatabase reopening(directory.path);
    expectError([&] { reopening.load(); }, "Unfinished");
    data.retryRecovery();
    assert(!data.needsManualRecovery() && data.isDirty());
    assert(read(directory.path / "films.txt") == original);
    data.save();
    assert(!data.isDirty());
    reopening.load();
    assert(reopening.films.findById(1)->title() == "Changed");

    TemporaryDirectory invalidDirectory;
    CinemaDatabase invalid(invalidDirectory.path);
    populate(invalid);
    invalid.save();
    const auto tickets = read(invalidDirectory.path / "tickets.txt");
    invalid.tickets.insert(Ticket(2, *invalid.screenings.findById(1),
                                  *invalid.seats.findById(2), "2020-01-02 23:00", 80000));
    expectError([&] { invalid.save(); }, "before screening");
    assert(invalid.isDirty() && !fs::exists(invalidDirectory.path / ".cms-save"));
    assert(read(invalidDirectory.path / "tickets.txt") == tickets);
}

fs::path injectedDirectory;
void breakRealWrite(const char* phase, std::size_t index) {
    if (std::string(phase) == "write" && index == 2) {
        fs::create_directory(injectedDirectory / ".cms-save" / "new" / "seats.txt");
    }
}
void breakRealInstall(const char* phase, std::size_t index) {
    if (std::string(phase) == "install" && index == 2) {
        fs::remove(injectedDirectory / ".cms-save" / "new" / "seats.txt");
    }
}

void testRealIoFailures() {
    for (auto hook : {breakRealWrite, breakRealInstall}) {
        TemporaryDirectory directory;
        injectedDirectory = directory.path;
        CinemaDatabase data(directory.path);
        populate(data);
        data.save();
        const auto previous = read(directory.path / "films.txt");
        data.films.update(1, Film(1, "Changed", 120));
        CinemaDatabaseTestAccess::hook(data, hook);
        expectError([&] { data.save(); }, "disk state restored");
        assert(data.isDirty() && read(directory.path / "films.txt") == previous);
    }
    // Linux's full device accepts opening but rejects writes, including buffered close.
    if (fs::exists("/dev/full")) {
        expectError([] {
            std::ofstream output = fileio::openOutput("/dev/full", fileio::filmHeader);
            output.close();
        }, "");
    }
}

void testAllocationFailures() {
    TemporaryDirectory directory;
    CinemaDatabase original(directory.path);
    populate(original);
    original.save();
    // Exercise our codec; global allocation failure inside libstdc++'s directory
    // iterator can terminate in a noexcept internal function before reaching us.
    bool loaded = false;
    for (int budget = 0; budget < 3000; ++budget) {
        FilmRepository staged;
        allocationsBeforeFailure = budget;
        bool failed = false;
        try {
            const std::vector<fileio::Row> rows = fileio::readTable(
                directory.path / "films.txt", fileio::filmHeader);
            for (const fileio::Row& row : rows) {
                assert(staged.insert(fileio::readFilm(row)));
            }
        } catch (const std::exception&) {
            failed = true;
        }
        allocationsBeforeFailure = -1;
        if (failed) {
            assertOriginal(original);
        } else {
            assert(staged.size() == 1 && staged.findById(1)->title() == u8"Phim Vi\u1ec7t");
            loaded = true;
            break;
        }
    }
    assert(loaded);

    bool saved = false;
    for (int budget = 0; budget < 4000; ++budget) {
        allocationsBeforeFailure = budget;
        bool failed = false;
        try {
            std::ofstream output = fileio::openOutput(
                directory.path / "temporary.txt", fileio::filmHeader);
            LinkedList<const Film*> records;
            original.films.list(records);
            for (const Film* record : records) {
                const Film& film = *record;
                fileio::writeFilm(output, film);
            }
            output.close();
        } catch (const std::exception&) {
            failed = true;
        }
        allocationsBeforeFailure = -1;
        if (failed) {
            assertOriginal(original);
        } else {
            assert(read(directory.path / "temporary.txt") == read(directory.path / "films.txt"));
            saved = true;
            break;
        }
    }
    assert(saved);
    failAllocation = true;
    testSaveFailures();
    failAllocation = false;
}

void testDemoData() {
    const auto demo = std::filesystem::path(__FILE__).parent_path().parent_path() / "data" / "demo";
    CinemaDatabase data(demo);
    assert(data.load() == CinemaDatabase::LoadResult::Loaded);
    const auto recordCount = [&](const char* name) {
        std::ifstream input(demo / name);
        std::string line;
        assert(std::getline(input, line)); // Header is not a record.
        std::size_t count = 0;
        while (std::getline(input, line)) {
            ++count;
        }
        assert(input.eof());
        return count;
    };
    assert(data.films.size() == recordCount("films.txt"));
    assert(data.rooms.size() == recordCount("auditoriums.txt"));
    assert(data.seats.size() == recordCount("seats.txt"));
    assert(data.screenings.size() == recordCount("screenings.txt"));
    assert(data.tickets.size() == recordCount("tickets.txt") && !data.isDirty());
}

void testTextFieldSplitting() {
    assert(fileio::splitFields("") == std::vector<std::string>{""});
    assert(fileio::splitFields("A") == std::vector<std::string>{"A"});
    assert(fileio::splitFields("|A||") == (std::vector<std::string>{"", "A", "", ""}));
    assert(fileio::splitFields("A|B") == (std::vector<std::string>{"A", "B"}));
}

std::string checkpointPhase;
std::size_t checkpointIndex;
fs::path checkpointPath;
void pauseAtCheckpoint(const char* phase, std::size_t index) {
    if (checkpointPhase == phase && checkpointIndex == index) {
        write(checkpointPath, "ready");
        std::cin.get(); // Parent kills this process here: no exception/destructor rollback.
        std::abort();
    }
}

int recoveryChild(int argc, char** argv) {
    const std::string mode = argv[1];
    CinemaDatabase data(argv[2]);
    if (mode == "--prepare") {
        populate(data);
        data.save();
        return 0;
    }
    if (mode == "--verify") {
        data.load();
        assertOriginal(data);
        data.validate();
        return 0;
    }
    if (argc == 5) {
        checkpointPhase = argv[3];
        checkpointIndex = std::stoul(argv[4]);
        checkpointPath = data.directory() / "checkpoint";
        CinemaDatabaseTestAccess::hook(data, pauseAtCheckpoint);
    }
    if (mode == "--recover") {
        assert(data.canRecoverInterruptedSave());
        data.recoverInterruptedSave();
        data.load();
        assertOriginal(data);
        return 0;
    }
    assert(mode == "--save");
    data.load();
    data.films.update(1, Film(1, "Interrupted title", 120));
    data.rooms.update(1, Auditorium(1, "Interrupted room", 2, 2));
    data.seats.update(1, Seat(1, *data.rooms.findById(1), 1, 2));
    data.seats.update(2, Seat(2, *data.rooms.findById(1), 1, 1));
    data.screenings.update(1, Screening(1, *data.films.findById(1), *data.rooms.findById(1),
                                       "2020-01-02 23:00", 95000));
    data.tickets.update(1, Ticket(1, *data.screenings.findById(1), *data.seats.findById(1),
                                 "2020-01-01 10:00", 95000));
    data.save();
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 3 || argc == 5) {
        return recoveryChild(argc, argv);
    }
    static_assert(!std::is_copy_constructible_v<CinemaDatabase>);
    static_assert(!std::is_move_constructible_v<CinemaDatabase>);
    testTextFieldSplitting();
    testEmptyAndRoundTrip();
    testBadInput();
    testSchedulingRulesBelongToService();
    testNamedRowsAndEntityFile();
    testSoftDeletePersistence();
    testFileSetAndEncoding();
    testSaveFailures();
    testFailedRecoveryAndValidation();
    testRealIoFailures();
    testAllocationFailures();
    testDemoData();
    std::cout << "CinemaDatabase checks passed\n";
}
