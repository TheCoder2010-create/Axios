#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

namespace axios::core {

enum class ErrorCode {
    Ok = 0,
    InvalidArgument,
    ConfigError,
    IoError,
    NotFound,
    AlreadyExists,
    InsufficientMemory,
    HardwareUnavailable,
    BackendError,
    NotImplemented,
    InternalError
};

[[nodiscard]] std::string error_code_to_string(ErrorCode code);

struct Error {
    ErrorCode code = ErrorCode::InternalError;
    std::string message;
    std::string context;

    [[nodiscard]] std::string format() const;

    static Error make(ErrorCode code, std::string message, std::string context = {}) {
        return Error{code, std::move(message), std::move(context)};
    }
};

template <typename T>
class Result {
public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error err) : data_(std::move(err)) {}

    [[nodiscard]] bool ok() const noexcept { return std::holds_alternative<T>(data_); }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] const T& value() const& {
        if (!ok()) {
            throw std::runtime_error(error().format());
        }
        return std::get<T>(data_);
    }

    [[nodiscard]] T& value() & {
        if (!ok()) {
            throw std::runtime_error(error().format());
        }
        return std::get<T>(data_);
    }

    [[nodiscard]] T&& value() && {
        if (!ok()) {
            throw std::runtime_error(error().format());
        }
        return std::get<T>(std::move(data_));
    }

    [[nodiscard]] T value_or(T fallback) const {
        return ok() ? std::get<T>(data_) : std::move(fallback);
    }

    [[nodiscard]] const Error& error() const& { return std::get<Error>(data_); }

private:
    std::variant<T, Error> data_;
};

class Status {
public:
    Status() = default;
    Status(Error err) : error_(std::move(err)), ok_(false) {}

    static Status Ok() { return Status{}; }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ok_; }
    [[nodiscard]] const Error& error() const& { return error_; }

private:
    Error error_{ErrorCode::Ok, "", ""};
    bool ok_ = true;
};

}  // namespace axios::core
