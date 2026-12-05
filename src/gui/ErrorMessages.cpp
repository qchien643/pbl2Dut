#include "gui/ErrorMessages.h"
#include "shared/errors/ApplicationError.h"

QString errorMessage(ErrorCode code)
{
    switch (code)
    {
    case ErrorCode::NotFound:
        return QStringLiteral("Không tìm thấy bản ghi có mã đã nhập.");
    case ErrorCode::FilmTitleExists:
        return QStringLiteral("Tên phim đã tồn tại, kể cả phim đã đánh dấu xóa. Hãy xem cả đã xóa hoặc chọn tên khác.");
    case ErrorCode::RoomNameExists:
        return QStringLiteral("Tên phòng đã tồn tại, kể cả phòng đã đánh dấu xóa. Hãy chọn tên khác.");
    case ErrorCode::FilmDurationLocked:
        return QStringLiteral("Phim đã có suất chiếu: chỉ được sửa tên, không đổi thời lượng.");
    case ErrorCode::FilmReferenced:
        return QStringLiteral("Không thể xóa phim đã có suất chiếu, kể cả suất đã qua. Hãy xóa hết suất của phim trước; suất đã bán vé không được xóa.");
    case ErrorCode::RoomReferenced:
        return QStringLiteral("Không thể sửa hoặc xóa vĩnh viễn phòng đã có suất chiếu. Nút Xóa phòng chỉ đánh dấu và giữ dữ liệu lịch sử.");
    case ErrorCode::DeletedScreeningParent:
        return QStringLiteral("Không thể chọn phim hoặc phòng đã xóa cho liên kết mới. Chỉ được giữ liên kết cũ của suất đang sửa.");
    case ErrorCode::ScreeningOverlap:
        return QStringLiteral("Khoảng chiếu và 15 phút nghỉ bị trùng với suất khác trong phòng.");
    case ErrorCode::ScreeningNotFuture:
        return QStringLiteral("Giờ bắt đầu phải ở tương lai.");
    case ErrorCode::ScreeningHasTickets:
        return QStringLiteral("Suất đã bán vé nên không thể sửa hoặc xóa, kể cả khi đã chiếu xong. Dữ liệu được giữ để tra cứu và tính doanh thu; không hỗ trợ hủy hoặc hoàn tiền.");
    case ErrorCode::CashConfirmationRequired:
        return QStringLiteral("Cần xác nhận đã nhận đủ tiền mặt trước khi bán vé.");
    case ErrorCode::InvalidScreeningSeat:
        return QStringLiteral("Ghế không thuộc phòng của suất chiếu. Hãy chọn lại ghế trên sơ đồ mới.");
    case ErrorCode::ScreeningStarted:
        return QStringLiteral("Suất chiếu đã bắt đầu, không thể bán vé.");
    case ErrorCode::SeatAlreadySold:
        return QStringLiteral("Ghế này vừa được bán. Hãy chọn ghế khác.");
    case ErrorCode::WriteFailed:
        return QStringLiteral("Chưa ghi được thay đổi vào kho dữ liệu. Hãy giữ thông tin đang nhập; không tự động thực hiện lại thao tác bán vé.");
    case ErrorCode::EmptyName:
        return QStringLiteral("Tên không được để trống.");
    case ErrorCode::InvalidName:
        return QStringLiteral("Tên không được chứa dấu | hoặc ký tự điều khiển.");
    case ErrorCode::SearchWordTooShort:
        return QStringLiteral("Mỗi từ tìm tên phim cần ít nhất 3 ký tự. Để trống để xem tất cả.");
    case ErrorCode::StorageError:
        return QStringLiteral("Không thể mở hoặc lưu bộ dữ liệu TXT.");
    case ErrorCode::UnexpectedError:
        return QStringLiteral("Không thực hiện được thao tác.");
    }
    return QStringLiteral("Không thực hiện được thao tác: mã lỗi không xác định.");
}

QString errorText(const std::exception& error, ErrorCode fallback)
{
    ErrorCode code = fallback;
    const ApplicationError* applicationError = dynamic_cast<const ApplicationError*>(&error);
    // Load/save failures describe the data file/session, even if an entity validator threw.
    if (applicationError != nullptr && fallback != ErrorCode::StorageError)
    {
        code = applicationError->code();
    }
    QString message = errorMessage(code);
    if (code == ErrorCode::UnexpectedError || code == ErrorCode::StorageError
        || code == ErrorCode::WriteFailed)
    {
        message += QStringLiteral("\nChi tiết: ") + QString::fromUtf8(error.what());
    }
    return message;
}
