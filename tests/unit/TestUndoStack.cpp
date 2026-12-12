// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/UndoStack.h"
#include <iostream>
#include <cstdlib>

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while(0)

using namespace editor::core;

class ValueCommand : public ICommand {
public:
    ValueCommand(int& target, int delta)
        : m_target(target), m_delta(delta) {}

    void execute() override { m_target += m_delta; }
    void undo() override { m_target -= m_delta; }
    std::string description() const override { return "ValueCommand"; }

private:
    int& m_target;
    int m_delta;
};

int main() {
    std::cout << "[TestUndoStack] Iniciando testes de Undo/Redo...\n";

    int val = 100;
    UndoStack stack;
    int changeNotifications = 0;
    stack.setOnChanged([&]() { ++changeNotifications; });

    TEST_ASSERT(!stack.canUndo());
    TEST_ASSERT(!stack.canRedo());

    stack.push(std::make_unique<ValueCommand>(val, 50));
    TEST_ASSERT(val == 150);
    TEST_ASSERT(stack.canUndo());
    TEST_ASSERT(!stack.canRedo());
    TEST_ASSERT(changeNotifications == 1);

    stack.push(std::make_unique<ValueCommand>(val, -20));
    TEST_ASSERT(val == 130);

    stack.undo();
    TEST_ASSERT(val == 150);
    TEST_ASSERT(stack.canUndo());
    TEST_ASSERT(stack.canRedo());

    stack.undo();
    TEST_ASSERT(val == 100);
    TEST_ASSERT(!stack.canUndo());
    TEST_ASSERT(stack.canRedo());

    stack.redo();
    TEST_ASSERT(val == 150);
    stack.redo();
    TEST_ASSERT(val == 130);
    TEST_ASSERT(!stack.canRedo());

    std::cout << "[TestUndoStack] Sucesso nos testes de Undo/Redo!\n";
    return 0;
}
