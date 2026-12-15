// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace editor::core {

class ICommand {
public:
    virtual ~ICommand() = default;
    virtual void execute() = 0;
    virtual void undo() = 0;
    [[nodiscard]] virtual std::string description() const = 0;
    [[nodiscard]] virtual std::string mergeKey() const { return description(); }
    [[nodiscard]] virtual std::size_t memoryCost() const { return sizeof(ICommand); }
};

class UndoStack {
public:
    using Clock = std::chrono::steady_clock;

    UndoStack() = default;

    void push(std::unique_ptr<ICommand> command) {
        if (!command) return;
        m_undoHistory.push_back(std::move(command));
        m_redoHistory.clear();
        m_undoHistory.back()->execute();
        m_lastPushAt = Clock::now();
        m_hasLastPush = true;
        trim();
        notifyChanged();
    }

     
     
     
     
    bool tryCoalesce(const std::string& desc,
                     const std::function<void(ICommand&)>& apply,
                     std::chrono::milliseconds window = std::chrono::milliseconds(600)) {
        if (!apply || m_undoHistory.empty() || !m_hasLastPush) return false;
        if (Clock::now() - m_lastPushAt > window) return false;
        auto& top = *m_undoHistory.back();
        if (desc.empty() || top.mergeKey() != desc) return false;
        apply(top);
        m_redoHistory.clear();
        m_lastPushAt = Clock::now();
        trim();
        return true;
    }

    [[nodiscard]] const ICommand* top() const noexcept {
        return m_undoHistory.empty() ? nullptr : m_undoHistory.back().get();
    }
    void breakCoalescing() noexcept { m_hasLastPush = false; }

    [[nodiscard]] bool canUndo() const noexcept {
        return !m_undoHistory.empty();
    }

    [[nodiscard]] bool canRedo() const noexcept {
        return !m_redoHistory.empty();
    }

    void undo() {
        if (!canUndo()) return;
        auto cmd = std::move(m_undoHistory.back());
        m_undoHistory.pop_back();
        try {
            cmd->undo();
        } catch (...) {
            m_undoHistory.push_back(std::move(cmd));
            throw;
        }
        m_redoHistory.push_back(std::move(cmd));
        m_hasLastPush = false;
        notifyChanged();
    }

    void redo() {
        if (!canRedo()) return;
        auto cmd = std::move(m_redoHistory.back());
        m_redoHistory.pop_back();
        try {
            cmd->execute();
        } catch (...) {
            m_redoHistory.push_back(std::move(cmd));
            throw;
        }
        m_undoHistory.push_back(std::move(cmd));
        m_hasLastPush = false;
        notifyChanged();
    }

    void clear() {
        m_undoHistory.clear();
        m_redoHistory.clear();
        m_hasLastPush = false;
        notifyChanged();
    }

    void setOnChanged(std::function<void()> callback) {
        m_onChanged = std::move(callback);
    }

    void setMaxDepth(std::size_t depth) {
        m_maxDepth = depth;
        trim();
    }
    void setMaxMemory(std::size_t bytes) { m_maxMemory = bytes; trim(); }
    std::size_t memoryUsed() const {
        std::size_t result = 0;
        for (const auto& entry : m_undoHistory) result += entry->memoryCost();
        for (const auto& entry : m_redoHistory) result += entry->memoryCost();
        return result;
    }

private:
    void trim() {
        while (m_maxDepth > 0 && m_undoHistory.size() > m_maxDepth) {
            m_undoHistory.erase(m_undoHistory.begin());
        }
        while (m_maxMemory && memoryUsed() > m_maxMemory && m_undoHistory.size() > 1)
            m_undoHistory.erase(m_undoHistory.begin());
        while (m_maxMemory && memoryUsed() > m_maxMemory && !m_redoHistory.empty())
            m_redoHistory.erase(m_redoHistory.begin());
    }

    void notifyChanged() {
        if (m_onChanged) {
            m_onChanged();
        }
    }

    std::vector<std::unique_ptr<ICommand>> m_undoHistory;
    std::vector<std::unique_ptr<ICommand>> m_redoHistory;
    std::function<void()> m_onChanged;
    Clock::time_point m_lastPushAt{};
    bool m_hasLastPush{false};
    std::size_t m_maxDepth{100};
    std::size_t m_maxMemory{256 * 1024 * 1024};
};

}
