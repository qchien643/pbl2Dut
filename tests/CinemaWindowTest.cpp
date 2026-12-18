#ifdef NDEBUG
#undef NDEBUG
#endif

#include "persistence/CinemaDatabase.h"
#include "shared/errors/ApplicationError.h"
#include "services/CatalogService.h"
#include "services/ScreeningService.h"
#include "services/TicketService.h"
#include "gui/CinemaWindow.h"
#include "gui/ErrorMessages.h"

#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QDateEdit>
#include <QDateTimeEdit>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <cassert>
#include <fstream>
#include <iostream>

template <typename T>
T* child(QObject& parent, const char* name) {
    auto* found = parent.findChild<T*>(name);
    assert(found);
    return found;
}

void answerConfirmation(bool accept) {
    QTimer::singleShot(0, [accept] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box);
        child<QPushButton>(*box, accept ? "confirmYes" : "confirmCancel")->click();
    });
}

void dismissError() {
    QTimer::singleShot(0, [] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box && box->icon() == QMessageBox::Critical);
        box->accept();
    });
}

void fillDialog(const QString& title, const QString& duration, bool accept = true) {
    QTimer::singleShot(0, [=] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->objectName() == "filmDialog");
        child<QLineEdit>(*dialog, "filmTitle")->setText(title);
        child<QLineEdit>(*dialog, "filmDuration")->setText(duration);
        if (accept) {
            child<QPushButton>(*dialog, "filmSubmit")->click();
        } else {
            dialog->reject();
        }
    });
}

void fillRoomDialog(const QString& name, const QString& rows, const QString& columns) {
    QTimer::singleShot(0, [=] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->objectName() == "roomDialog");
        child<QPushButton>(*dialog, "roomSubmit")->click();
        assert(dialog->isVisible() && !child<QLabel>(*dialog, "roomError")->isHidden());
        child<QLineEdit>(*dialog, "roomName")->setText(name);
        child<QLineEdit>(*dialog, "roomRows")->setText(rows);
        child<QLineEdit>(*dialog, "roomColumns")->setText(columns);
        child<QPushButton>(*dialog, "roomSubmit")->click();
    });
}

void fillScreeningDialog(const QDateTime& start, const QString& price) {
    QTimer::singleShot(0, [=] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->objectName() == "screeningDialog");
        child<QDateTimeEdit>(*dialog, "screeningStart")->setDateTime(start);
        child<QLineEdit>(*dialog, "screeningPrice")->setText(price);
        child<QPushButton>(*dialog, "screeningSubmit")->click();
    });
}

std::string uiClock() { return "2026-10-19 10:00"; }

std::filesystem::path path(const QTemporaryDir& directory) {
    return std::filesystem::u8path(directory.path().toUtf8().toStdString());
}

int rowForId(QTableWidget* table, EntityId id) {
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, 0)->data(Qt::DisplayRole).toLongLong() == id) return row;
    }
    return -1;
}

void testStartup() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    answerConfirmation(false);
    assert(!loadCinemaDatabase(data));
    assert(!data.isReady() && std::filesystem::is_empty(path(directory)));
    answerConfirmation(true);
    assert(loadCinemaDatabase(data));
    assert(data.isReady() && std::filesystem::is_empty(path(directory)));
    data.save();

    std::ofstream(path(directory) / "films.txt") << "broken\n";
    CinemaDatabase broken(path(directory));
    dismissError();
    assert(!loadCinemaDatabase(broken));
    assert(!broken.isReady());
    QFile file(directory.filePath("films.txt"));
    assert(file.open(QIODevice::ReadOnly) && file.readAll() == "broken\n");
}

void testFilmsAndClose() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets);
    TicketService tickets(data.seats, data.screenings, data.tickets);
    CinemaWindow window(data, catalog, screenings, tickets);
    window.show();
    QApplication::processEvents();
    auto* table = child<QTableWidget>(window, "filmTable");
    auto* add = child<QPushButton>(window, "addFilm");
    auto* edit = child<QPushButton>(window, "editFilm");
    auto* remove = child<QPushButton>(window, "deleteFilm");
    auto* search = child<QLineEdit>(window, "filmSearch");
    auto* mode = child<QComboBox>(window, "searchMode");
    child<QTabWidget>(window, "mainTabs")->setCurrentWidget(child<QWidget>(window, "filmTab"));
    assert(table->rowCount() == 0 && !edit->isEnabled() && !remove->isEnabled());
    search->setFocus();
    QApplication::processEvents();
    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(search, &tab);
    assert(QApplication::focusWidget() == add);
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(dialog, &escape);
    });
    add->click();
    assert(data.films.empty());

    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        auto* title = child<QLineEdit>(*dialog, "filmTitle");
        auto* duration = child<QLineEdit>(*dialog, "filmDuration");
        auto* submit = child<QPushButton>(*dialog, "filmSubmit");
        submit->click();
        assert(dialog->isVisible() && !child<QLabel>(*dialog, "filmError")->isHidden());
        title->setText(QString::fromUtf8(u8"Phim Việt"));
        duration->setText("0");
        submit->click();
        assert(dialog->isVisible() && title->text() == QString::fromUtf8(u8"Phim Việt"));
        duration->setText("9223372036854775808");
        submit->click();
        assert(dialog->isVisible());
        duration->setText("120");
        submit->click();
    });
    add->click();
    assert(table->rowCount() == 1 && data.films.findById(1)->title() == u8"Phim Việt");
    assert(data.isDirty() && window.isWindowModified());
    assert(std::filesystem::is_empty(path(directory)));
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        child<QLineEdit>(*dialog, "filmTitle")->setText(QString::fromUtf8(u8" Phim Việt "));
        child<QLineEdit>(*dialog, "filmDuration")->setText("90");
        child<QPushButton>(*dialog, "filmSubmit")->click();
        assert(dialog->isVisible());
        assert(child<QLabel>(*dialog, "filmError")->text().contains(QString::fromUtf8(u8"Tên phim đã tồn tại")));
        dialog->reject();
    });
    add->click();
    assert(data.films.size() == 1 && data.films.nextId() == 2);
    fillDialog("Cancelled", "100", false);
    add->click();
    assert(data.films.size() == 1);
    fillDialog("Other", "90");
    add->click();
    assert(data.films.size() == 2);
    search->setText(QString::fromUtf8(u8"Việt"));
    assert(table->rowCount() == 1 && table->item(0, 0)->text() == "1");
    for (const QString text : {QStringLiteral("VIET"), QStringLiteral("viet phim"),
                               QStringLiteral("viett phim")}) {
        search->setText(text);
        assert(table->rowCount() == 1 && table->item(0, 0)->text() == "1");
    }
    search->setText("vi");
    assert(table->rowCount() == 0 && child<QLabel>(window, "filmResults")->text().contains(QStringLiteral("3")));
    mode->setCurrentIndex(1);
    search->setText("invalid");
    assert(table->rowCount() == 0);
    search->setText("999");
    assert(table->rowCount() == 0);
    search->setText("1");
    assert(table->rowCount() == 1);
    table->selectRow(0);
    fillDialog(QString::fromUtf8(u8"Tên mới"), "110");
    edit->click();
    assert(data.films.findById(1)->durationMinutes() == 110);
    assert(data.films.findById(1)->title() == u8"Tên mới");

    // Historical relationships loaded through the core still constrain UI edits.
    catalog.addRoom("Room", 1, 1);
    data.screenings.insert(Screening(1, *data.films.findById(1), *data.rooms.findById(1),
                                      "2020-01-01 18:00", 80000));
    mode->setCurrentIndex(1);
    search->setText("1");
    table->selectRow(0);
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        child<QLineEdit>(*dialog, "filmTitle")->setText("Scheduled rename");
        child<QLineEdit>(*dialog, "filmDuration")->setText("111");
        child<QPushButton>(*dialog, "filmSubmit")->click();
        assert(dialog->isVisible() && !child<QLabel>(*dialog, "filmError")->isHidden());
        assert(child<QLineEdit>(*dialog, "filmTitle")->text() == "Scheduled rename");
        child<QLineEdit>(*dialog, "filmDuration")->setText("110");
        child<QPushButton>(*dialog, "filmSubmit")->click();
    });
    edit->click();
    assert(data.films.findById(1)->title() == "Scheduled rename");
    search->setText("1");
    table->selectRow(0);
    answerConfirmation(true);
    remove->click();
    assert(data.films.findById(1)->isDeleted() && table->rowCount() == 0);
    search->setText("2");
    table->selectRow(0);
    answerConfirmation(false);
    remove->click();
    assert(!data.films.findById(2)->isDeleted());
    answerConfirmation(true);
    remove->click();
    assert(data.films.findById(2)->isDeleted() && table->rowCount() == 0);

    mode->setCurrentIndex(0);
    search->clear();
    if (const auto screenshot = qEnvironmentVariable("PBL2_UI_SCREENSHOT"); !screenshot.isEmpty()) {
        assert(window.grab().save(screenshot + ".desktop.png"));
    }
    window.resize(560, 400);
    QApplication::processEvents();
    if (const auto screenshot = qEnvironmentVariable("PBL2_UI_SCREENSHOT"); !screenshot.isEmpty()) {
        assert(window.grab().save(screenshot));
    }
    answerConfirmation(false);
    assert(!window.close() && window.isVisible());

    // A real save failure must keep the window/RAM open, including via the exit button.
    std::filesystem::create_directory(path(directory) / ".cms-save");
    QTimer::singleShot(0, [] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box);
        dismissError();
        child<QPushButton>(*box, "confirmYes")->click();
    });
    child<QPushButton>(window, "exitButton")->click();
    assert(window.isVisible() && data.isDirty() && data.films.size() == 2);
    assert(!std::filesystem::exists(path(directory) / "films.txt"));
    std::filesystem::remove(path(directory) / ".cms-save");
    answerConfirmation(true);
    assert(window.close());
    assert(!window.isVisible() && !data.isDirty());
    CinemaDatabase reopened(path(directory));
    reopened.load();
    assert(reopened.films.size() == 2 && reopened.films.findById(1)->title() == "Scheduled rename");
    assert(reopened.films.findById(1)->isDeleted() && reopened.films.findById(2)->isDeleted());
    CatalogService nextCatalog(reopened.films, reopened.rooms, reopened.seats,
                               reopened.screenings, reopened.roomStorage);
    ScreeningService nextScreenings(reopened.films, reopened.rooms, reopened.screenings, reopened.tickets);
    TicketService nextTickets(reopened.seats, reopened.screenings, reopened.tickets);
    CinemaWindow next(reopened, nextCatalog, nextScreenings, nextTickets);
    next.show();
    answerConfirmation(true);
    child<QPushButton>(next, "exitButton")->click();
    assert(!next.isVisible() && std::filesystem::exists(path(directory) / ".cms-backup-2"));
}

void testShortTitleDuplicates() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets);
    TicketService tickets(data.seats, data.screenings, data.tickets);
    CinemaWindow window(data, catalog, screenings, tickets);
    window.show();
    child<QTabWidget>(window, "mainTabs")->setCurrentWidget(child<QWidget>(window, "filmTab"));
    auto* add = child<QPushButton>(window, "addFilm");
    auto* table = child<QTableWidget>(window, "filmTable");
    fillDialog("Up", "90");
    add->click();
    assert(table->rowCount() == 1 && data.films.titleExistsExact("Up"));
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        child<QLineEdit>(*dialog, "filmTitle")->setText(" Up ");
        child<QLineEdit>(*dialog, "filmDuration")->setText("90");
        child<QPushButton>(*dialog, "filmSubmit")->click();
        assert(dialog->isVisible());
        assert(child<QLineEdit>(*dialog, "filmTitle")->text() == " Up ");
        assert(child<QLabel>(*dialog, "filmError")->text().contains(QString::fromUtf8(u8"Tên phim đã tồn tại")));
        dialog->reject();
    });
    add->click();
    assert(data.films.size() == 1);
    table->selectRow(0);
    fillDialog("Up", "91");
    child<QPushButton>(window, "editFilm")->click();
    assert(data.films.findById(1)->durationMinutes() == 91);
    table->selectRow(0);
    answerConfirmation(true);
    child<QPushButton>(window, "deleteFilm")->click();
    assert(data.films.size() == 1 && data.films.findById(1)->isDeleted());
    assert(table->rowCount() == 0 && data.films.titleExistsExact("Up"));
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        child<QLineEdit>(*dialog, "filmTitle")->setText("Up");
        child<QLineEdit>(*dialog, "filmDuration")->setText("92");
        child<QPushButton>(*dialog, "filmSubmit")->click();
        assert(dialog->isVisible());
        assert(child<QLabel>(*dialog, "filmError")->text().contains(QString::fromUtf8(u8"đã đánh dấu xóa")));
        dialog->reject();
    });
    add->click();
    assert(table->rowCount() == 0 && data.films.size() == 1);
    answerConfirmation(true);
    assert(window.close());
    CinemaDatabase reopened(path(directory));
    reopened.load();
    assert(reopened.films.titleExistsExact("Up"));
}

void testCompleteWorkflow() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets, uiClock);
    TicketService tickets(data.seats, data.screenings, data.tickets, uiClock);
    assert(catalog.addFilm("Film", 120) == 1);
    CinemaWindow window(data, catalog, screenings, tickets);
    window.show();
    QApplication::processEvents();
    auto* tabs = child<QTabWidget>(window, "mainTabs");

    tabs->setCurrentWidget(child<QWidget>(window, "roomTab"));
    fillRoomDialog("Room", "2", "3");
    child<QPushButton>(window, "addRoom")->click();
    auto* roomTable = child<QTableWidget>(window, "roomTable");
    assert(roomTable->rowCount() == 1 && data.rooms.size() == 1 && data.seats.size() == 6);
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        child<QLineEdit>(*dialog, "roomName")->setText(" Room ");
        child<QLineEdit>(*dialog, "roomRows")->setText("1");
        child<QLineEdit>(*dialog, "roomColumns")->setText("1");
        child<QPushButton>(*dialog, "roomSubmit")->click();
        assert(dialog->isVisible());
        assert(child<QLabel>(*dialog, "roomError")->text().contains(QString::fromUtf8(u8"Tên phòng đã tồn tại")));
        dialog->reject();
    });
    child<QPushButton>(window, "addRoom")->click();
    assert(data.rooms.size() == 1 && data.seats.size() == 6 && data.rooms.nextId() == 2);
    roomTable->selectRow(rowForId(roomTable, 1));
    auto* roomSeats = child<QTableWidget>(window, "roomSeatTable");
    assert(roomSeats->rowCount() == 2 && roomSeats->columnCount() == 3);
    assert(roomSeats->item(1, 2)->text() == "H2-G3");
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->objectName() == "roomDialog");
        child<QLineEdit>(*dialog, "roomName")->setText("Room A");
        child<QLineEdit>(*dialog, "roomRows")->setText("2");
        child<QLineEdit>(*dialog, "roomColumns")->setText("2");
        child<QPushButton>(*dialog, "roomSubmit")->click();
    });
    child<QPushButton>(window, "editRoom")->click();
    assert(data.rooms.findById(1)->name() == "Room A" && data.seats.size() == 4);
    fillRoomDialog("Spare", "1", "1");
    child<QPushButton>(window, "addRoom")->click();
    assert(data.rooms.size() == 2 && data.seats.size() == 5);
    roomTable->selectRow(rowForId(roomTable, 2));
    const EntityId keptSeatId = catalog.seatMap(1)->at(0, 0).seatId;
    const Seat* keptSeat = data.seats.findById(keptSeatId);
    answerConfirmation(false);
    child<QPushButton>(window, "deleteRoom")->click();
    assert(data.rooms.size() == 2 && data.seats.size() == 5);
    QTimer::singleShot(0, [] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box && box->text().contains(QString::fromUtf8(u8"vẫn được giữ")));
        assert(box->defaultButton() == child<QPushButton>(*box, "confirmCancel"));
        child<QPushButton>(*box, "confirmYes")->click();
    });
    child<QPushButton>(window, "deleteRoom")->click();
    assert(data.rooms.size() == 2 && data.rooms.findById(2)->isDeleted() && data.seats.size() == 5);
    assert(data.seats.findById(keptSeatId) == keptSeat);

    tabs->setCurrentWidget(child<QWidget>(window, "screeningTab"));
    fillScreeningDialog(QDateTime(QDate(2099, 1, 1), QTime(18, 0)), "80000");
    child<QPushButton>(window, "addScreening")->click();
    auto* screeningTable = child<QTableWidget>(window, "screeningTable");
    assert(screeningTable->rowCount() == 1 && data.screenings.size() == 1);
    assert(screeningTable->item(0, 4)->text() == "2099-01-01 20:00");
    screeningTable->selectRow(rowForId(screeningTable, 1));
    fillScreeningDialog(QDateTime(QDate(2099, 1, 1), QTime(18, 0)), "85000");
    child<QPushButton>(window, "editScreening")->click();
    assert(data.screenings.findById(1)->ticketPrice() == 85000);
    fillScreeningDialog(QDateTime(QDate(2099, 1, 1), QTime(20, 15)), "90000");
    child<QPushButton>(window, "addScreening")->click();
    assert(data.screenings.size() == 2);
    screeningTable->selectRow(rowForId(screeningTable, 2));
    answerConfirmation(false);
    child<QPushButton>(window, "deleteScreening")->click();
    assert(data.screenings.size() == 2);
    answerConfirmation(true);
    child<QPushButton>(window, "deleteScreening")->click();
    assert(data.screenings.size() == 1);

    tabs->setCurrentWidget(child<QWidget>(window, "saleTab"));
    child<QDateEdit>(window, "reportDate")->setDate(QDate(2026, 10, 19));
    child<QCheckBox>(window, "saleUseDate")->setChecked(false);
    auto* saleShows = child<QTableWidget>(window, "saleScreeningTable");
    assert(saleShows->rowCount() == 1);
    saleShows->selectRow(0);
    auto* saleSeats = child<QTableWidget>(window, "saleSeatTable");
    assert(saleSeats->rowCount() == 2 && saleSeats->columnCount() == 2);
    saleSeats->cellClicked(0, 0);
    assert(child<QPushButton>(window, "sellTicket")->isEnabled());
    assert(child<QLabel>(window, "saleDetails")->text().contains("H1-G1"));
    answerConfirmation(false);
    child<QPushButton>(window, "sellTicket")->click();
    assert(data.tickets.empty() && child<QPushButton>(window, "sellTicket")->isEnabled());
    answerConfirmation(true);
    child<QPushButton>(window, "sellTicket")->click();
    assert(data.tickets.size() == 1 && saleSeats->item(0, 0)->text().startsWith(QString::fromUtf8(u8"×")));
    assert(child<QLabel>(window, "saleResults")->text().contains("#1"));
    assert(child<QTableWidget>(window, "dailyTicketTable")->rowCount() == 1);

    tabs->setCurrentWidget(child<QWidget>(window, "queryTab"));
    assert(child<QLineEdit>(window, "ticketId")->text() == "1");
    assert(child<QLabel>(window, "ticketResult")->text().contains("Film"));
    child<QDateEdit>(window, "reportDate")->setDate(QDate(2026, 10, 19));
    assert(child<QLabel>(window, "reportCount")->text() == "1");
    assert(child<QLabel>(window, "reportRevenue")->text().contains("85"));
    auto* dailyTickets = child<QTableWidget>(window, "dailyTicketTable");
    assert(dailyTickets->item(0, 2)->text() == "Film");
    dailyTickets->clearSelection();
    child<QLineEdit>(window, "ticketId")->clear();
    child<QLabel>(window, "ticketResult")->clear();
    dailyTickets->selectRow(0);
    assert(child<QLineEdit>(window, "ticketId")->text() == "1");
    assert(child<QLabel>(window, "ticketResult")->text().contains("H1-G1"));
    child<QDateEdit>(window, "reportDate")->setDate(QDate(2026, 10, 20));
    assert(dailyTickets->rowCount() == 0);
    assert(child<QLabel>(window, "dailyTicketStatus")->text().contains(QString::fromUtf8(u8"Không có vé")));
    child<QLineEdit>(window, "ticketId")->setText("1");
    child<QPushButton>(window, "lookupTicket")->click();
    assert(child<QDateEdit>(window, "reportDate")->date() == QDate(2026, 10, 19));
    assert(dailyTickets->rowCount() == 1);
    assert(!dailyTickets->selectedItems().isEmpty());

    tabs->setCurrentWidget(child<QWidget>(window, "screeningTab"));
    screeningTable->selectRow(rowForId(screeningTable, 1));
    answerConfirmation(true);
    child<QPushButton>(window, "deleteScreening")->click();
    assert(data.screenings.size() == 1);
    assert(child<QLabel>(window, "screeningResults")->text().contains(QString::fromUtf8(u8"đã bán vé")));
    assert(child<QLabel>(window, "screeningResults")->text().contains(QString::fromUtf8(u8"không hỗ trợ hủy")));
    tabs->setCurrentWidget(child<QWidget>(window, "roomTab"));
    roomTable->selectRow(rowForId(roomTable, 1));
    answerConfirmation(true);
    child<QPushButton>(window, "deleteRoom")->click();
    assert(data.rooms.size() == 2 && data.rooms.findById(1)->isDeleted());
    assert(roomTable->rowCount() == 0 && roomSeats->rowCount() == 0);
    assert(data.seats.findById(keptSeatId) == keptSeat && data.tickets.size() == 1);
    tabs->setCurrentWidget(child<QWidget>(window, "filmTab"));
    auto* filmTable = child<QTableWidget>(window, "filmTable");
    filmTable->selectRow(rowForId(filmTable, 1));
    answerConfirmation(true);
    child<QPushButton>(window, "deleteFilm")->click();
    assert(data.films.findById(1)->isDeleted() && data.screenings.size() == 1);
    tabs->setCurrentWidget(child<QWidget>(window, "queryTab"));
    child<QLineEdit>(window, "ticketId")->setText("1");
    child<QPushButton>(window, "lookupTicket")->click();
    assert(dailyTickets->rowCount() == 1 && child<QLabel>(window, "ticketResult")->text().contains("Film"));
    assert(child<QLabel>(window, "reportCount")->text() == "1");
    assert(child<QLabel>(window, "reportRevenue")->text().contains("85"));

    if (const auto screenshot = qEnvironmentVariable("PBL2_COMPLETE_UI_SCREENSHOT"); !screenshot.isEmpty()) {
        const char* tabNames[] = {"saleTab", "filmTab", "roomTab", "screeningTab", "queryTab"};
        const char* suffixes[] = {"sale", "films", "rooms", "screenings", "query"};
        window.resize(1100, 720);
        for (int index = 0; index < 5; ++index) {
            tabs->setCurrentWidget(child<QWidget>(window, tabNames[index]));
            QApplication::processEvents();
            assert(window.grab().save(screenshot + "." + suffixes[index] + ".png"));
        }
        window.resize(700, 500);
        tabs->setCurrentWidget(child<QWidget>(window, "queryTab"));
        QApplication::processEvents();
        assert(window.grab().save(screenshot + ".query-small.png"));
        tabs->setCurrentWidget(child<QWidget>(window, "saleTab"));
        QApplication::processEvents();
        assert(window.grab().save(screenshot + ".small.png"));
    }

    answerConfirmation(true);
    assert(window.close());
    CinemaDatabase reopened(path(directory));
    reopened.load();
    assert(reopened.films.size() == 1 && reopened.rooms.size() == 2);
    assert(reopened.films.findById(1)->isDeleted() && reopened.rooms.findById(1)->isDeleted());
    assert(reopened.seats.size() == 5 && reopened.screenings.size() == 1 && reopened.tickets.size() == 1);
}

void testSaleTabState() {
    static const char* now = "2099-01-01 17:59";
    const auto clock = [] { return std::string(now); };
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets, clock);
    TicketService tickets(data.seats, data.screenings, data.tickets, clock);
    catalog.addFilm("Film", 90);
    catalog.addRoom("Room", 1, 3);
    const auto show = screenings.add(1, 1, "2099-01-01 18:00", 90000);
    const auto nextShow = screenings.add(1, 1, "2099-01-01 20:00", 110000);
    tickets.sell(show, 1, true);

    CinemaWindow window(data, catalog, screenings, tickets);
    child<QCheckBox>(window, "saleUseDate")->setChecked(false);
    auto* shows = child<QTableWidget>(window, "saleScreeningTable");
    shows->selectRow(rowForId(shows, show));
    auto* seats = child<QTableWidget>(window, "saleSeatTable");
    auto* sell = child<QPushButton>(window, "sellTicket");
    auto* details = child<QLabel>(window, "saleDetails");
    const QString summary = details->text().section("\n\n", 0, 0);
    assert(!(seats->item(0, 0)->flags() & Qt::ItemIsEnabled));
    seats->cellClicked(0, 0);
    assert(!sell->isEnabled());
    seats->cellClicked(0, 1);
    assert(sell->isEnabled() && details->text() == summary + QStringLiteral("\nGhế: H1-G2"));

    now = "2099-01-01 18:00";
    seats->item(0, 2)->setData(Qt::UserRole + 2, "original layout");
    seats->cellClicked(0, 2);
    assert(!sell->isEnabled() && details->text() == summary);
    assert(seats->item(0, 2)->data(Qt::UserRole + 2).toString() == "original layout");
    assert(child<QLabel>(window, "saleResults")->text().contains(QStringLiteral("đã bắt đầu")));
    assert(data.tickets.size() == 1);

    shows->selectRow(rowForId(shows, nextShow));
    assert(!sell->isEnabled() && details->text().contains("20:00"));
    assert(seats->item(0, 0)->flags() & Qt::ItemIsEnabled);
    seats->cellClicked(0, 0);
    assert(sell->isEnabled());
    QTimer::singleShot(0, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box && box->text().contains(QStringLiteral("Ghế: H1-G1")));
        shows->selectRow(rowForId(shows, show));
        child<QPushButton>(*box, "confirmYes")->click();
    });
    sell->click();
    assert(!sell->isEnabled() && data.tickets.size() == 1);

    shows->selectRow(rowForId(shows, nextShow));
    seats->cellClicked(0, 0);
    answerConfirmation(true);
    sell->click();
    assert(data.tickets.size() == 2 && data.tickets.isSeatSold(nextShow, 1));

    seats->cellClicked(0, 1);
    assert(sell->isEnabled());
    QTimer::singleShot(0, [&] {
        now = "2099-01-01 20:00";
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        assert(box);
        child<QPushButton>(*box, "confirmYes")->click();
    });
    sell->click();
    assert(!sell->isEnabled() && data.tickets.size() == 2);
    assert(child<QLabel>(window, "saleResults")->text().contains(QStringLiteral("đã bắt đầu")));
}

void testDeletedChoices() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets, uiClock);
    TicketService tickets(data.seats, data.screenings, data.tickets, uiClock);
    catalog.addFilm("Hidden", 90);
    catalog.addFilm("Active", 90);
    catalog.addRoom("Hidden room", 1, 1);
    catalog.addRoom("Active room", 1, 1);
    screenings.add(1, 1, "2099-01-01 18:00", 50000);
    catalog.softDeleteFilm(1);
    catalog.softDeleteRoom(1);
    CinemaWindow window(data, catalog, screenings, tickets);
    window.show();
    auto* tabs = child<QTabWidget>(window, "mainTabs");
    tabs->setCurrentWidget(child<QWidget>(window, "filmTab"));
    auto* films = child<QTableWidget>(window, "filmTable");
    auto* includeFilms = child<QCheckBox>(window, "filmIncludeDeleted");
    assert(!includeFilms->isChecked() && films->rowCount() == 1);
    child<QLineEdit>(window, "filmSearch")->setText("Hidden");
    assert(films->rowCount() == 0);
    includeFilms->setChecked(true);
    assert(films->rowCount() == 1 && films->item(0, 3)->text() == QString::fromUtf8(u8"Đã xóa"));
    films->selectRow(0);
    assert(!child<QPushButton>(window, "deleteFilm")->isEnabled());
    child<QComboBox>(window, "searchMode")->setCurrentIndex(1);
    child<QLineEdit>(window, "filmSearch")->setText("1");
    assert(films->rowCount() == 1);
    includeFilms->setChecked(false);
    assert(films->rowCount() == 0);
    includeFilms->setChecked(true);
    assert(films->rowCount() == 1);
    child<QLineEdit>(window, "filmSearch")->clear();
    assert(films->rowCount() == 2);
    tabs->setCurrentWidget(child<QWidget>(window, "roomTab"));
    auto* rooms = child<QTableWidget>(window, "roomTable");
    assert(rooms->rowCount() == 1);
    child<QCheckBox>(window, "roomIncludeDeleted")->setChecked(true);
    rooms->selectRow(rowForId(rooms, 1));
    assert(rooms->rowCount() == 2 && !child<QPushButton>(window, "deleteRoom")->isEnabled());
    assert(child<QTableWidget>(window, "roomSeatTable")->rowCount() == 1);

    tabs->setCurrentWidget(child<QWidget>(window, "screeningTab"));
    for (const char* name : {"screeningFilmFilter", "screeningRoomFilter", "saleFilmFilter", "saleRoomFilter"}) {
        auto* combo = child<QComboBox>(window, name);
        assert(combo->count() == 3 && combo->findData(qlonglong(1)) >= 0);
        assert(combo->itemText(combo->findData(qlonglong(1))).contains(QString::fromUtf8(u8"Đã xóa")));
        combo->setCurrentIndex(combo->findData(qlonglong(1)));
    }
    assert(child<QTableWidget>(window, "screeningTable")->rowCount() == 1);
    child<QCheckBox>(window, "saleUseDate")->setChecked(false);
    assert(child<QTableWidget>(window, "saleScreeningTable")->rowCount() == 1);
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        assert(child<QComboBox>(*dialog, "screeningFilm")->count() == 1);
        assert(child<QComboBox>(*dialog, "screeningFilm")->currentData().toLongLong() == 2);
        assert(child<QComboBox>(*dialog, "screeningRoom")->currentData().toLongLong() == 2);
        dialog->reject();
    });
    child<QPushButton>(window, "addScreening")->click();
    child<QTableWidget>(window, "screeningTable")->selectRow(0);
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog);
        assert(child<QComboBox>(*dialog, "screeningFilm")->currentData().toLongLong() == 1);
        assert(child<QComboBox>(*dialog, "screeningRoom")->currentData().toLongLong() == 1);
        child<QLineEdit>(*dialog, "screeningPrice")->setText("60000");
        child<QPushButton>(*dialog, "screeningSubmit")->click();
    });
    child<QPushButton>(window, "editScreening")->click();
    assert(screenings.find(1).ticketPrice() == 60000);
    // Refreshing combos after a deletion must keep a filter on the old marked ID.
    tabs->setCurrentWidget(child<QWidget>(window, "filmTab"));
    films->selectRow(rowForId(films, 2));
    answerConfirmation(true);
    child<QPushButton>(window, "deleteFilm")->click();
    assert(child<QComboBox>(window, "screeningFilmFilter")->currentData().toLongLong() == 1);
    assert(child<QComboBox>(window, "saleFilmFilter")->currentData().toLongLong() == 1);
    tabs->setCurrentWidget(child<QWidget>(window, "screeningTab"));
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && !child<QPushButton>(*dialog, "screeningSubmit")->isEnabled());
        assert(!child<QLabel>(*dialog, "screeningError")->isHidden());
        dialog->reject();
    });
    child<QPushButton>(window, "addScreening")->click();
    answerConfirmation(true);
    assert(window.close());
}

void testLargeSampleSearch() {
    const auto sample = std::filesystem::path(__FILE__).parent_path().parent_path() / "data" / "sample-reviewed";
    QTemporaryDir directory;
    assert(directory.isValid());
    for (const char* file : {"films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt"})
        std::filesystem::copy_file(sample / file, path(directory) / file);
    CinemaDatabase data(path(directory));
    assert(data.load() == CinemaDatabase::LoadResult::Loaded && data.films.size() == 1000);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets);
    TicketService tickets(data.seats, data.screenings, data.tickets);
    CinemaWindow window(data, catalog, screenings, tickets);
    child<QTabWidget>(window, "mainTabs")->setCurrentWidget(child<QWidget>(window, "filmTab"));
    auto* table = child<QTableWidget>(window, "filmTable");
    auto* search = child<QLineEdit>(window, "filmSearch");
    assert(table->rowCount() == 1000);
    for (const char* query : {"nguyen trai", "trai nguyen", "nguy", "guy", "nguyn trai"}) {
        search->setText(query);
        LinkedList<const Film*> expected;
        data.films.searchTitleSequential(query, expected);
        assert(table->rowCount() == static_cast<int>(expected.size()) && rowForId(table, 1) >= 0);
    }
    table->selectRow(rowForId(table, 1));
    const Film* address = data.films.findById(1);
    fillDialog(QString::fromUtf8(u8"Huyền Thoại Mới"), "90");
    child<QPushButton>(window, "editFilm")->click();
    assert(data.films.findById(1) == address);
    search->setText("nguyen trai");
    LinkedList<const Film*> expectedAfterRename;
    data.films.searchTitleSequential("nguyen trai", expectedAfterRename);
    assert(table->rowCount() == static_cast<int>(expectedAfterRename.size()) && rowForId(table, 1) < 0);
    search->setText("huyen thoai moi");
    assert(rowForId(table, 1) >= 0);
    catalog.softDeleteFilm(1);
    catalog.softDeleteRoom(1);
    assert(data.seats.size() == 664 && data.tickets.size() == 136463);
    answerConfirmation(true);
    assert(window.close());
    CinemaDatabase reopened(path(directory));
    assert(reopened.load() == CinemaDatabase::LoadResult::Loaded);
    assert(reopened.films.findById(1)->isDeleted() && reopened.rooms.findById(1)->isDeleted());
    LinkedList<const Film*> result;
    reopened.films.searchTitle("huyen thoai moi", result);
    assert(result.size() == 1 && (*result.begin())->id() == 1);
}

struct CinemaDatabaseTestAccess {
    static void hook(CinemaDatabase& data, void (*callback)(const char*, std::size_t)) {
        data.beforeFileStep_ = callback;
    }
};

void failInstallAndRecovery(const char* phase, std::size_t index) {
    if ((std::string(phase) == "install" && index == 2)
        || (std::string(phase) == "restore" && index == 0)) {
        throw std::runtime_error("Injected disk failure");
    }
}

void testSaveRecovery() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase data(path(directory));
    data.load(true);
    CatalogService catalog(data.films, data.rooms, data.seats, data.screenings, data.roomStorage);
    ScreeningService screenings(data.films, data.rooms, data.screenings, data.tickets);
    TicketService tickets(data.seats, data.screenings, data.tickets);
    catalog.addFilm("Original", 90);
    data.save();
    catalog.updateFilm(1, "Kept in RAM", 90);
    CinemaWindow window(data, catalog, screenings, tickets);
    window.show();
    CinemaDatabaseTestAccess::hook(data, failInstallAndRecovery);
    for (int attempt = 0; attempt < 2; ++attempt) {
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            assert(box);
            dismissError();
            child<QPushButton>(*box, "confirmYes")->click();
        });
        assert(!window.close() && window.isVisible());
        assert(data.needsManualRecovery() && data.isDirty());
        assert(data.films.findById(1)->title() == "Kept in RAM");
        assert(std::filesystem::is_regular_file(path(directory) / ".cms-save" / "old" / "films.txt"));
    }
    CinemaDatabaseTestAccess::hook(data, nullptr);
    answerConfirmation(true);
    assert(window.close() && !data.isDirty() && !data.needsManualRecovery());
    CinemaDatabase reopened(path(directory));
    reopened.load();
    assert(reopened.films.findById(1)->title() == "Kept in RAM");
}

void testErrorMessages() {
    const ApplicationError first{ErrorCode::SeatAlreadySold, "Old diagnostic"};
    const ApplicationError renamed{ErrorCode::SeatAlreadySold, "A completely different diagnostic"};
    assert(errorText(first) == errorText(renamed));
    assert(errorText(first) == errorMessage(ErrorCode::SeatAlreadySold));
    assert(errorText(ApplicationError{ErrorCode::NotFound, "Seat is already sold"})
           == errorMessage(ErrorCode::NotFound)); // Message text never selects behavior.
    assert(errorText(std::runtime_error("Disk is full"), ErrorCode::StorageError).contains("Disk is full"));
    assert(errorText(ApplicationError{ErrorCode::WriteFailed, "Rejected"}).contains("Rejected"));
    assert(errorText(std::runtime_error("Unexpected failure")).contains("Unexpected failure"));
    assert(errorText(std::runtime_error("Seat is already sold")).contains("Seat is already sold"));
    const std::exception& throughBase = first;
    assert(errorText(throughBase) == errorMessage(ErrorCode::SeatAlreadySold));
    assert(errorText(ApplicationError(ErrorCode::EmptyName, "Bad name in TXT"), ErrorCode::StorageError)
           .contains("Bad name in TXT"));
    for (ErrorCode code : {ErrorCode::NotFound, ErrorCode::FilmTitleExists, ErrorCode::RoomNameExists,
                          ErrorCode::FilmDurationLocked, ErrorCode::FilmReferenced, ErrorCode::RoomReferenced,
                          ErrorCode::DeletedScreeningParent, ErrorCode::ScreeningOverlap,
                          ErrorCode::ScreeningNotFuture, ErrorCode::ScreeningHasTickets,
                          ErrorCode::CashConfirmationRequired, ErrorCode::InvalidScreeningSeat,
                          ErrorCode::ScreeningStarted, ErrorCode::SeatAlreadySold, ErrorCode::WriteFailed,
                          ErrorCode::EmptyName, ErrorCode::InvalidName, ErrorCode::SearchWordTooShort,
                          ErrorCode::StorageError, ErrorCode::UnexpectedError}) {
        assert(!errorMessage(code).isEmpty());
        assert(errorMessage(code) != errorMessage(static_cast<ErrorCode>(999)));
    }
}

void testRestartRecovery() {
    QTemporaryDir directory;
    assert(directory.isValid());
    CinemaDatabase seed(path(directory));
    seed.load(true);
    seed.films.insert(Film(1, "Original", 90));
    seed.save();
    const auto stage = path(directory) / ".cms-save";
    std::filesystem::create_directories(stage / "old");
    std::filesystem::create_directory(stage / "new");
    for (const char* name : {"films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt"})
        std::filesystem::copy_file(path(directory) / name, stage / "old" / name);
    std::ofstream(stage / "backup-ready") << "pbl2-backup-v1\n";
    std::ofstream(path(directory) / "films.txt") << "broken\n";
    CinemaDatabase cancelled(path(directory));
    answerConfirmation(false);
    assert(!loadCinemaDatabase(cancelled) && !cancelled.isReady());
    assert(std::filesystem::exists(stage));
    QFile unchanged(directory.filePath("films.txt"));
    assert(unchanged.open(QIODevice::ReadOnly) && unchanged.readAll() == "broken\n");
    unchanged.close();
    CinemaDatabase restored(path(directory));
    answerConfirmation(true);
    assert(loadCinemaDatabase(restored));
    assert(restored.isReady() && !restored.isDirty());
    assert(restored.films.findById(1)->title() == "Original");
    assert(!std::filesystem::exists(stage));
}

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    app.setPalette(app.style()->standardPalette());
    app.setQuitOnLastWindowClosed(false);
    testErrorMessages();
    testRestartRecovery();
    testSaveRecovery();
    testStartup();
    testFilmsAndClose();
    testShortTitleDuplicates();
    testCompleteWorkflow();
    testSaleTabState();
    testDeletedChoices();
    testLargeSampleSearch();
    std::cout << "CinemaWindow checks passed\n";
}
