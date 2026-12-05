#pragma once

#include "shared/errors/ErrorCode.h"

#include <stdexcept>
#include <string>

class ApplicationError : public std::runtime_error
{
public:
    ApplicationError(ErrorCode code, const std::string& detail)
        : std::runtime_error(detail), code_(code) {}

    ErrorCode code() const { return code_; }

private:
    ErrorCode code_;
};
