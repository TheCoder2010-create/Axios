#include "axios/core/error.hpp"

#include <sstream>

namespace axios::core {

std::string error_code_to_string(ErrorCode code) {
    switch (code) {
        case ErrorCode::Ok:
            return "OK";
        case ErrorCode::InvalidArgument:
            return "INVALID_ARGUMENT";
        case ErrorCode::ConfigError:
            return "CONFIG_ERROR";
        case ErrorCode::IoError:
            return "IO_ERROR";
        case ErrorCode::NotFound:
            return "NOT_FOUND";
        case ErrorCode::AlreadyExists:
            return "ALREADY_EXISTS";
        case ErrorCode::InsufficientMemory:
            return "INSUFFICIENT_MEMORY";
        case ErrorCode::HardwareUnavailable:
            return "HARDWARE_UNAVAILABLE";
        case ErrorCode::BackendError:
            return "BACKEND_ERROR";
        case ErrorCode::NotImplemented:
            return "NOT_IMPLEMENTED";
        case ErrorCode::InternalError:
            return "INTERNAL_ERROR";
    }
    return "UNKNOWN";
}

std::string Error::format() const {
    std::ostringstream oss;
    oss << "[" << error_code_to_string(code) << "] " << message;
    if (!context.empty()) {
        oss << " (" << context << ")";
    }
    return oss.str();
}

}  // namespace axios::core
