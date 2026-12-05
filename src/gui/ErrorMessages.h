#pragma once

#include "shared/errors/ErrorCode.h"

#include <QString>
#include <exception>

QString errorMessage(ErrorCode code);
// Typed errors use their code; standard exceptions use the caller's fallback.
QString errorText(const std::exception& error, ErrorCode fallback = ErrorCode::UnexpectedError);
