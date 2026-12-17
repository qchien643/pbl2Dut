#include "persistence/CinemaDatabase.h"
#include "persistence/EntityFile.h"
#include "persistence/TextFile.h"

#include <exception>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <new>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
const char* const files[] = {
    "films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt"
};
const std::string backupMarker = "pbl2-backup-v1\n";

fs::file_status inspectPath(const fs::path& path) {
    std::error_code error;
    const fs::file_status result = fs::symlink_status(path, error);
    if (error && error != std::errc::no_such_file_or_directory) {
        throw fs::filesystem_error("Cannot inspect path", path, error);
    }
    return result;
}

int fileCount(const fs::path& directory) {
    if (!fs::is_directory(directory)) {
        throw std::runtime_error(directory.string() + ": Data directory must exist");
    }
    // Opening the iterator also checks that the directory can be read.
    const fs::directory_iterator readable(directory);
    (void)readable;
    int count = 0;
    for (const char* name : files) {
        const fs::path path = directory / name;
        const fs::file_status entry = inspectPath(path);
        if (fs::exists(entry)) {
            if (!fs::is_regular_file(entry)) {
                throw std::runtime_error(path.string() + ": Expected a regular file, not a symlink/directory");
            }
            ++count;
        }
    }
    return count;
}

void cleanOwnedStage(const fs::path& stage) {
    if (!fs::is_directory(inspectPath(stage))) {
        throw std::runtime_error("Owned staging directory is missing or replaced");
    }
    for (const char* subdirectory : {"new", "old"}) {
        const fs::path folder = stage / subdirectory;
        if (!fs::exists(inspectPath(folder))) {
            continue;
        }
        if (!fs::is_directory(inspectPath(folder))) {
            throw std::runtime_error("Staging subdirectory was replaced");
        }
        for (const char* name : files) {
            const fs::path path = folder / name;
            const fs::file_status entry = inspectPath(path);
            if (fs::exists(entry)) {
                if (!fs::is_regular_file(entry)) {
                    throw std::runtime_error("Unexpected staging entry; refusing to remove it");
                }
                fs::remove(path);
            }
        }
        fs::remove(folder); // Fails rather than deleting any unexpected contents.
    }
    for (const char* name : {"backup-ready", "backup-ready.tmp"}) {
        const fs::path marker = stage / name;
        if (fs::exists(inspectPath(marker))) {
            if (!fs::is_regular_file(inspectPath(marker))) {
                throw std::runtime_error("Unexpected backup marker; refusing to remove it");
            }
            fs::remove(marker);
        }
    }
    fs::remove(stage);
}

fs::path nextArchive(const fs::path& directory) {
    for (std::uint64_t suffix = 1;; ++suffix) {
        const fs::path archive = directory / (".cms-backup-" + std::to_string(suffix));
        if (!fs::exists(inspectPath(archive))) {
            return archive;
        }
        if (suffix == std::numeric_limits<std::uint64_t>::max()) {
            throw std::overflow_error("Backup names exhausted");
        }
    }
}

bool sameFileContents(const fs::path& first, const fs::path& second) {
    std::ifstream a(first, std::ios::binary), b(second, std::ios::binary);
    if (!a || !b) {
        throw std::runtime_error("Cannot verify restored files");
    }
    const bool equal = std::equal(std::istreambuf_iterator<char>(a), {},
                                 std::istreambuf_iterator<char>(b), {});
    if (a.bad() || b.bad()) {
        throw std::runtime_error("Cannot read restored files");
    }
    return equal;
}
}

CinemaDatabase::CinemaDatabase(fs::path directory)
    : roomStorage(rooms, seats, tickets), directory_(fs::absolute(directory).lexically_normal()) {}

bool CinemaDatabase::isReady() const {
    return ready_;
}

bool CinemaDatabase::needsManualRecovery() const {
    return recoveryRequired_;
}

const fs::path& CinemaDatabase::directory() const {
    return directory_;
}

bool CinemaDatabase::isDirty() const {
    return films.isDirty() || rooms.isDirty() || seats.isDirty()
        || screenings.isDirty() || tickets.isDirty();
}

void CinemaDatabase::markSaved() {
    films.markSaved();
    rooms.markSaved();
    seats.markSaved();
    screenings.markSaved();
    tickets.markSaved();
}

CinemaDatabase::LoadResult CinemaDatabase::load(bool confirmEmpty) {
    if (ready_ || isDirty() || !films.empty() || !rooms.empty() || !seats.empty()
        || !screenings.empty() || !tickets.empty()) {
        throw std::logic_error("Load requires a fresh CinemaDatabase instance");
    }
    const int count = fileCount(directory_);
    if (fs::exists(inspectPath(directory_ / ".cms-save"))) {
        throw std::runtime_error("Unfinished save in .cms-save; inspect/restore the complete backup before loading");
    }
    if (count == 0) {
        for (const fs::directory_entry& entry : fs::directory_iterator(directory_)) {
            if (entry.path().filename().string().find(".cms-backup-") == 0) {
                throw std::runtime_error("Data files missing but backups exist; restore instead of starting empty");
            }
        }
        if (!confirmEmpty) {
            return LoadResult::NeedsEmptyConfirmation;
        }
        ready_ = true;
        return LoadResult::Loaded;
    }
    if (count != 5) {
        for (const char* name : files) {
            if (!fs::exists(inspectPath(directory_ / name))) {
                throw std::runtime_error((directory_ / name).string() + ": Incomplete data set; file is missing");
            }
        }
    }
    CinemaDatabase staged(directory_);
    // Load referenced objects first. Each text table is discarded after conversion.
    {
        const fs::path path = directory_ / files[0];
        const std::vector<fileio::Row> rows = fileio::readTable(path, fileio::filmHeader, fileio::legacyFilmHeader);
        std::size_t line = 1;
        try {
            for (const fileio::Row& row : rows) {
                ++line;
                const Film film = fileio::readFilm(row);
                if (!staged.films.insert(film)) {
                    throw std::invalid_argument("Duplicate primary key");
                }
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
        }
    }
    {
        const fs::path path = directory_ / files[1];
        const std::vector<fileio::Row> rows = fileio::readTable(path, fileio::auditoriumHeader, fileio::legacyAuditoriumHeader);
        std::size_t line = 1;
        try {
            for (const fileio::Row& row : rows) {
                ++line;
                const Auditorium room = fileio::readAuditorium(row);
                if (!staged.rooms.insert(room)) {
                    throw std::invalid_argument("Duplicate primary key");
                }
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
        }
    }
    {
        const fs::path path = directory_ / files[2];
        const std::vector<fileio::Row> rows = fileio::readTable(path, fileio::seatHeader);
        std::size_t line = 1;
        try {
            for (const fileio::Row& row : rows) {
                ++line;
                const Seat seat = fileio::readSeat(row, staged.rooms);
                if (!staged.seats.insert(seat)) {
                    throw std::invalid_argument("Duplicate primary key");
                }
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
        }
    }
    {
        const fs::path path = directory_ / files[3];
        const std::vector<fileio::Row> rows = fileio::readTable(path, fileio::screeningHeader);
        std::size_t line = 1;
        try {
            for (const fileio::Row& row : rows) {
                ++line;
                const Screening screening = fileio::readScreening(row, staged.films, staged.rooms);
                if (!staged.screenings.insert(screening)) {
                    throw std::invalid_argument("Duplicate primary key");
                }
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
        }
    }
    {
        const fs::path path = directory_ / files[4];
        const std::vector<fileio::Row> rows = fileio::readTable(path, fileio::ticketHeader);
        std::size_t line = 1;
        try {
            for (const fileio::Row& row : rows) {
                ++line;
                const Ticket ticket = fileio::readTicket(row, staged.screenings, staged.seats);
                if (!staged.tickets.insert(ticket)) {
                    throw std::invalid_argument("Duplicate screening-seat ticket or primary key");
                }
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
        }
    }
    // Install only after every table is valid; swapping nodes preserves associations.
    staged.validate();
    films.replaceWith(staged.films);
    rooms.replaceWith(staged.rooms);
    seats.replaceWith(staged.seats);
    screenings.replaceWith(staged.screenings);
    tickets.replaceWith(staged.tickets);
    markSaved();
    ready_ = true;
    hadFiles_ = true;
    return LoadResult::Loaded;
}

void CinemaDatabase::validate() const {
    HashTable<std::string, bool> positions;
    HashTable<EntityId, std::size_t> seatCounts;
    HashTable<std::string, bool> soldSeats;
    fs::path path = directory_ / files[0];
    std::size_t line = 1;
    try {
        LinkedList<const Film*> filmRecords;
        films.list(filmRecords);
        for (const Film* record : filmRecords) {
            const Film& film = *record;
            ++line;
            Film(film.id(), film.title(), film.durationMinutes(), film.isDeleted());
            fileio::validateUtf8(film.title());
        }
        path = directory_ / files[2];
        line = 1;
        for (const Seat& seat : seats) {
            ++line;
            Seat(seat.id(), seat.auditorium(), seat.rowNumber(), seat.seatNumber());
            const Auditorium* room = rooms.findById(seat.auditoriumId());
            if (room != &seat.auditorium()
                || seat.rowNumber() > seat.auditorium().rowCount()
                || seat.seatNumber() > seat.auditorium().seatsPerRow()) {
                throw std::invalid_argument("Seat references a missing room or an out-of-range position");
            }
            const std::string key = std::to_string(seat.auditoriumId()) + ":"
                + std::to_string(seat.rowNumber()) + ":" + std::to_string(seat.seatNumber());
            if (!positions.insert(key, true)) {
                throw std::invalid_argument("Duplicate room-row-column");
            }
            std::size_t* count = seatCounts.find(room->id());
            if (count != nullptr) {
                ++*count;
            } else {
                seatCounts.insert(room->id(), 1);
            }
        }
        path = directory_ / files[1];
        line = 1;
        for (const Auditorium& room : rooms) {
            ++line;
            Auditorium(room.id(), room.name(), room.rowCount(), room.seatsPerRow(), room.isDeleted());
            fileio::validateUtf8(room.name());
            const std::size_t* count = seatCounts.find(room.id());
            if (count == nullptr || *count != static_cast<std::uint64_t>(room.capacity())) {
                throw std::invalid_argument("Room does not have its complete rectangular seat layout");
            }
        }
        path = directory_ / files[3];
        line = 1;
        LinkedList<const Screening*> screeningRecords;
        screenings.list(screeningRecords);
        for (const Screening* record : screeningRecords) {
            const Screening& screening = *record;
            ++line;
            Screening(screening.id(), screening.film(), screening.auditorium(),
                      screening.startTime(), screening.ticketPrice());
            if (films.findById(screening.filmId()) != &screening.film()
                || rooms.findById(screening.auditoriumId()) != &screening.auditorium()) {
                throw std::invalid_argument("Screening references a missing film or room");
            }
        }
        path = directory_ / files[4];
        line = 1;
        for (const Ticket& ticket : tickets) {
            ++line;
            Ticket(ticket.id(), ticket.screening(), ticket.seat(), ticket.soldAt(), ticket.unitPrice());
            if (screenings.findById(ticket.screeningId()) != &ticket.screening()
                || seats.findById(ticket.seatId()) != &ticket.seat()) {
                throw std::invalid_argument("Ticket references a missing screening/seat or the wrong room");
            }
            if (ticket.soldAt() >= ticket.screening().startTime()) {
                throw std::invalid_argument("Ticket must be sold before screening start");
            }
            const std::string key = std::to_string(ticket.screeningId()) + ":" + std::to_string(ticket.seatId());
            if (!soldSeats.insert(key, true)) {
                throw std::invalid_argument("Duplicate screening-seat ticket");
            }
        }
    } catch (const std::bad_alloc&) {
        throw;
    } catch (const std::exception& error) {
        throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + error.what());
    }
}

void CinemaDatabase::fileStep(const char* phase, std::size_t index) const {
    if (beforeFileStep_) {
        beforeFileStep_(phase, index);
    }
}

void CinemaDatabase::retryRecovery() {
    if (!recoveryRequired_) {
        return;
    }
    const fs::path stage = directory_ / ".cms-save";
    if (!ownsStage_ || !fs::is_directory(inspectPath(stage))
        || !fs::is_directory(inspectPath(stage / "old"))
        || !fs::is_directory(inspectPath(stage / "new"))) {
        throw std::runtime_error("Recovery staging directory is missing or replaced");
    }
    for (std::size_t i = 0; i < 5; ++i) {
        fileStep("restore", i);
        const fs::path original = directory_ / files[i];
        if (hadFiles_) {
            const fs::path backup = stage / "old" / files[i];
            const fs::path temporary = stage / "new" / files[i];
            if (!fs::is_regular_file(inspectPath(backup))) {
                throw std::runtime_error(backup.string() + ": Recovery requires a complete backup");
            }
            fs::copy_file(backup, temporary, fs::copy_options::overwrite_existing);
            fs::rename(temporary, original);
        } else if (fs::exists(inspectPath(original))) {
            if (!fs::is_regular_file(inspectPath(original))) {
                throw std::runtime_error(original.string() + ": Refusing to remove an unexpected entry");
            }
            fs::remove(original);
        }
    }
    recoveryRequired_ = false;
}

bool CinemaDatabase::canRecoverInterruptedSave() const {
    if (ready_ || isDirty() || !films.empty() || !rooms.empty() || !seats.empty()
        || !screenings.empty() || !tickets.empty()) {
        throw std::logic_error("Restart recovery requires a fresh CinemaDatabase instance");
    }
    const fs::path stage = directory_ / ".cms-save";
    if (!fs::exists(inspectPath(stage))) {
        return false;
    }
    if (!fs::is_directory(inspectPath(stage))) {
        throw std::runtime_error("Recovery stage must be a directory, not a symlink");
    }
    const fs::path marker = stage / "backup-ready";
    if (!fs::exists(inspectPath(marker))) {
        return false; // Legacy/first-save/incomplete backup: never guess the previous state.
    }
    if (!fs::is_regular_file(inspectPath(marker)) || fs::file_size(marker) != backupMarker.size()) {
        throw std::runtime_error("Invalid backup-ready marker");
    }
    std::ifstream input(marker, std::ios::binary);
    const std::string contents{std::istreambuf_iterator<char>(input), {}};
    if (!input || contents != backupMarker) {
        throw std::runtime_error("Invalid backup-ready version");
    }
    if (!fs::is_directory(inspectPath(stage / "old"))
        || !fs::is_directory(inspectPath(stage / "new"))) {
        throw std::runtime_error("Recovery folders are missing or replaced");
    }
    if (fileCount(stage / "old") != 5) {
        throw std::runtime_error("Recovery requires a complete backup");
    }
    // Validate all tables/FKs in an isolated database before overwriting anything.
    CinemaDatabase backup(stage / "old");
    if (backup.load() != LoadResult::Loaded) {
        throw std::runtime_error("Recovery backup cannot be loaded");
    }
    for (const char* name : files) {
        for (const fs::path& path : {directory_ / name, stage / "new" / name}) {
            const fs::file_status entry = inspectPath(path);
            if (fs::exists(entry) && !fs::is_regular_file(entry)) {
                throw std::runtime_error("Recovery destination is not a regular file");
            }
        }
    }
    return true;
}

void CinemaDatabase::recoverInterruptedSave() {
    if (!canRecoverInterruptedSave()) {
        throw std::runtime_error("No verified backup for interrupted save recovery");
    }
    const fs::path stage = directory_ / ".cms-save";
    const fs::path archive = nextArchive(directory_);
    // ponytail: process-interruption recovery, not power-loss durability or multi-writer locking.
    // Keep old immutable; repeating all five replacements is safe after another interruption.
    for (std::size_t i = 0; i < 5; ++i) {
        fileStep("recover", i);
        const fs::path temporary = stage / "new" / files[i];
        fs::copy_file(stage / "old" / files[i], temporary, fs::copy_options::overwrite_existing);
        fs::rename(temporary, directory_ / files[i]);
    }
    for (const char* name : files) {
        if (!sameFileContents(stage / "old" / name, directory_ / name)) {
            throw std::runtime_error("Restored data differs from the verified backup");
        }
    }
    fileStep("recovery-archive", 0);
    fs::rename(stage, archive); // Preserve evidence; load() remains a separate, explicit step.
}

void CinemaDatabase::save() {
    if (!ready_) {
        throw std::logic_error("Load and validate data before saving");
    }
    if (recoveryRequired_) {
        throw std::runtime_error("Previous rollback failed; preserve RAM and .cms-save for manual recovery");
    }
    validate();
    const int count = fileCount(directory_);
    if (count != (hadFiles_ ? 5 : 0)) {
        throw std::runtime_error("Data file set changed externally; refusing to overwrite it");
    }
    const fs::path stage = directory_ / ".cms-save";
    if (ownsStage_) {
        cleanOwnedStage(stage);
        ownsStage_ = false;
    }
    fs::path originals[5];
    fs::path temporary[5];
    fs::path backups[5];
    for (std::size_t i = 0; i < 5; ++i) {
        originals[i] = directory_ / files[i];
        temporary[i] = stage / "new" / files[i];
        backups[i] = stage / "old" / files[i];
    }
    const fs::path archive = nextArchive(directory_);
    if (!fs::create_directory(stage)) {
        throw std::runtime_error("Existing .cms-save must be inspected before saving");
    }
    ownsStage_ = true;
    std::size_t installed = 0;
    try {
        fs::create_directory(stage / "new");
        fs::create_directory(stage / "old");
        // Prepare all five files before touching the current data set.
        fileStep("write", 0);
        std::ofstream output = fileio::openOutput(temporary[0], fileio::filmHeader);
        LinkedList<const Film*> filmRecords;
        films.list(filmRecords);
        for (const Film* film : filmRecords) {
            fileio::writeFilm(output, *film);
        }
        output.close(); // Exceptions include errors flushing buffered data on close.
        fileStep("write", 1);
        output = fileio::openOutput(temporary[1], fileio::auditoriumHeader);
        for (const Auditorium& room : rooms) {
            fileio::writeAuditorium(output, room);
        }
        output.close();
        fileStep("write", 2);
        output = fileio::openOutput(temporary[2], fileio::seatHeader);
        for (const Seat& seat : seats) {
            fileio::writeSeat(output, seat);
        }
        output.close();
        fileStep("write", 3);
        output = fileio::openOutput(temporary[3], fileio::screeningHeader);
        LinkedList<const Screening*> screeningRecords;
        screenings.list(screeningRecords);
        for (const Screening* screening : screeningRecords) {
            fileio::writeScreening(output, *screening);
        }
        output.close();
        fileStep("write", 4);
        output = fileio::openOutput(temporary[4], fileio::ticketHeader);
        for (const Ticket& ticket : tickets) {
            fileio::writeTicket(output, ticket);
        }
        output.close();
        // Back up the complete old set before installing any new file.
        if (hadFiles_) {
            for (std::size_t i = 0; i < 5; ++i) {
                fileStep("backup", i);
                fs::copy_file(originals[i], backups[i]);
            }
            fileStep("backup-ready", 0);
            std::ofstream marker(stage / "backup-ready.tmp", std::ios::binary);
            marker.exceptions(std::ios::failbit | std::ios::badbit);
            marker << backupMarker;
            marker.close();
            fs::rename(stage / "backup-ready.tmp", stage / "backup-ready");
        }
        for (std::size_t i = 0; i < 5; ++i) {
            fileStep("install", i);
            fs::rename(temporary[i], originals[i]);
            ++installed;
        }
        fileStep("archive", 0);
        // Keep backups; an unfinished .cms-save blocks loading after interruption.
        fs::rename(stage, archive);
    } catch (...) {
        const std::exception_ptr originalError = std::current_exception();
        bool restored = true;
        // Roll back only files already installed; keep trying if one restore fails.
        for (std::size_t i = 0; i < installed; ++i) {
            try {
                fileStep("restore", i);
                if (hadFiles_) {
                    fs::copy_file(backups[i], temporary[i], fs::copy_options::overwrite_existing);
                    fs::rename(temporary[i], originals[i]);
                } else {
                    fs::remove(originals[i]);
                }
            } catch (...) {
                restored = false;
            }
        }
        recoveryRequired_ = !restored;
        try {
            std::rethrow_exception(originalError);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string("Save failed: ") + error.what()
                + (restored ? "; previous disk state restored; RAM and .cms-save retained"
                            : "; ROLLBACK FAILED; preserve RAM and .cms-save for manual recovery"));
        }
    }
    ownsStage_ = false;
    hadFiles_ = true;
    markSaved();
}
