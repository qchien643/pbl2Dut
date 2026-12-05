#pragma once

// Shared identifiers; UI wording belongs in gui/ErrorMessages.cpp.
enum class ErrorCode
{
    NotFound,
    FilmTitleExists,
    RoomNameExists,
    FilmDurationLocked,
    FilmReferenced,
    RoomReferenced,
    DeletedScreeningParent,
    ScreeningOverlap,
    ScreeningNotFuture,
    ScreeningHasTickets,
    CashConfirmationRequired,
    InvalidScreeningSeat,
    ScreeningStarted,
    SeatAlreadySold,
    WriteFailed,
    EmptyName,
    InvalidName,
    SearchWordTooShort,
    StorageError,
    UnexpectedError
};
