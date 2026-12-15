// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <variant>
#include <string>
#include <stdexcept>
#include <utility>

namespace editor::core {

template <typename T, typename E = std::string>
class Result {
public:
    static Result<T, E> ok(T value) {
        return Result<T, E>(std::in_place_index<0>, std::move(value));
    }

    static Result<T, E> error(E err) {
        return Result<T, E>(std::in_place_index<1>, std::move(err));
    }

    [[nodiscard]] bool isOk() const noexcept {
        return m_storage.index() == 0;
    }

    [[nodiscard]] bool isError() const noexcept {
        return m_storage.index() == 1;
    }

    explicit operator bool() const noexcept {
        return isOk();
    }

    [[nodiscard]] const T& value() const& {
        if (!isOk()) {
            throw std::runtime_error("Attempted to access value on Error Result");
        }
        return std::get<0>(m_storage);
    }

    [[nodiscard]] T& value() & {
        if (!isOk()) {
            throw std::runtime_error("Attempted to access value on Error Result");
        }
        return std::get<0>(m_storage);
    }

    [[nodiscard]] T valueOr(T fallback) const {
        if (isOk()) {
            return std::get<0>(m_storage);
        }
        return fallback;
    }

    [[nodiscard]] const E& error() const& {
        if (!isError()) {
            throw std::runtime_error("Attempted to access error on Ok Result");
        }
        return std::get<1>(m_storage);
    }

    [[nodiscard]] E& error() & {
        if (!isError()) {
            throw std::runtime_error("Attempted to access error on Ok Result");
        }
        return std::get<1>(m_storage);
    }

private:
    template <size_t I, typename Arg>
    Result(std::in_place_index_t<I> tag, Arg&& arg)
        : m_storage(tag, std::forward<Arg>(arg)) {}

    std::variant<T, E> m_storage;
};

template <typename E>
class Result<void, E> {
public:
    static Result<void, E> ok() {
        return Result<void, E>(true, E{});
    }

    static Result<void, E> error(E err) {
        return Result<void, E>(false, std::move(err));
    }

    [[nodiscard]] bool isOk() const noexcept { return m_ok; }
    [[nodiscard]] bool isError() const noexcept { return !m_ok; }
    explicit operator bool() const noexcept { return m_ok; }

    [[nodiscard]] const E& error() const {
        if (m_ok) {
            throw std::runtime_error("Attempted to access error on Ok Result");
        }
        return m_error;
    }

private:
    Result(bool ok, E err) : m_ok(ok), m_error(std::move(err)) {}
    bool m_ok;
    E m_error;
};

}
