// MSix UI — error codes and Result<T>.
#pragma once

#include "msix/ui/export.hpp"

#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace msix::ui {

/// Native API error codes (bridge errors sent to JavaScript use string codes instead,
/// see bridge.hpp).
enum class Errc {
    invalid_argument = 1,
    invalid_state,
    not_found,
    already_exists,
    unsupported,        ///< The engine or render mode cannot do this (see Capabilities).
    limit_exceeded,
    permission_denied,
    io_error,
    parse_error,
    engine_unavailable, ///< Browser runtime missing or failed to start.
    engine_failed,      ///< Browser process failure.
    timeout,
    closed,
    internal,
};

MSIX_UI_API const char* to_string(Errc code) noexcept;

struct Error {
    Errc code = Errc::internal;
    std::string message;
};

inline Error make_error(Errc code, std::string message = {}) { return Error{code, std::move(message)}; }

/// Value-or-error. Check ok() before value(); value() on an error is a programming error.
template <class T>
class [[nodiscard]] Result {
public:
    Result(T value) : v_(std::in_place_index<0>, std::move(value)) {} // NOLINT(google-explicit-constructor)
    Result(Error error) : v_(std::in_place_index<1>, std::move(error)) {} // NOLINT(google-explicit-constructor)

    bool ok() const noexcept { return v_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }
    T& value() & { return std::get<0>(v_); }
    const T& value() const& { return std::get<0>(v_); }
    T value() && { return std::get<0>(std::move(v_)); }
    const Error& error() const { return std::get<1>(v_); }
    T* operator->() { return &std::get<0>(v_); }
    const T* operator->() const { return &std::get<0>(v_); }

private:
    std::variant<T, Error> v_;
};

template <>
class [[nodiscard]] Result<void> {
public:
    Result() = default;
    Result(Error error) : e_(std::move(error)) {} // NOLINT(google-explicit-constructor)
    bool ok() const noexcept { return !e_.has_value(); }
    explicit operator bool() const noexcept { return ok(); }
    const Error& error() const { return *e_; }

private:
    std::optional<Error> e_;
};

} // namespace msix::ui
