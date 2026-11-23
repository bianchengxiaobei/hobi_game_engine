#pragma once

#include <string>
#include <utility>
#include <variant>

#include <hbn/core/assert.hpp>

namespace hbn {

struct Error {
    std::string message;
};

template <typename T> class Result {
  public:
    static Result success(T value) { return Result(std::move(value)); }

    static Result failure(std::string message) { return Result(Error{std::move(message)}); }

    bool hasValue() const noexcept { return std::holds_alternative<T>(storage_); }

    explicit operator bool() const noexcept { return hasValue(); }

    T& value() & {
        HBN_ASSERT(hasValue());
        return std::get<T>(storage_);
    }

    const T& value() const& {
        HBN_ASSERT(hasValue());
        return std::get<T>(storage_);
    }

    T&& value() && {
        HBN_ASSERT(hasValue());
        return std::get<T>(std::move(storage_));
    }

    const std::string& error() const& {
        HBN_ASSERT(!hasValue());
        return std::get<Error>(storage_).message;
    }

    std::string&& error() && {
        HBN_ASSERT(!hasValue());
        return std::move(std::get<Error>(storage_).message);
    }

  private:
    explicit Result(T value) : storage_(std::move(value)) {}
    explicit Result(Error error) : storage_(std::move(error)) {}

    std::variant<T, Error> storage_;
};

template <> class Result<void> {
  public:
    static Result success() noexcept { return Result(true, {}); }

    static Result failure(std::string message) { return Result(false, std::move(message)); }

    bool hasValue() const noexcept { return ok_; }

    explicit operator bool() const noexcept { return ok_; }

    void value() const noexcept { HBN_ASSERT(ok_); }

    const std::string& error() const& {
        HBN_ASSERT(!ok_);
        return error_;
    }

    std::string&& error() && {
        HBN_ASSERT(!ok_);
        return std::move(error_);
    }

  private:
    Result(bool ok, std::string error) : ok_(ok), error_(std::move(error)) {}

    bool ok_;
    std::string error_;
};

} // namespace hbn
