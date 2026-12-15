// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PreviewFrameMailbox.h"

#include <cstdlib>
#include <iostream>

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while (false)

using editor::app::PreviewFrameMailbox;

int main() {
    PreviewFrameMailbox mailbox;
    QImage red(2, 2, QImage::Format_RGBA8888);
    red.fill(Qt::red);
    mailbox.publish(red);

    const auto first = mailbox.snapshot();
    TEST_ASSERT(first.pending);
    TEST_ASSERT(first.image.pixelColor(0, 0) == QColor(Qt::red));

    QImage blue(2, 2, QImage::Format_RGBA8888);
    blue.fill(Qt::blue);
    mailbox.publish(blue);

     
    TEST_ASSERT(!mailbox.acknowledge(first.revision));
    const auto latest = mailbox.snapshot();
    TEST_ASSERT(latest.pending);
    TEST_ASSERT(latest.revision > first.revision);
    TEST_ASSERT(latest.image.pixelColor(0, 0) == QColor(Qt::blue));
    TEST_ASSERT(mailbox.acknowledge(latest.revision));

    const auto acknowledged = mailbox.snapshot();
    TEST_ASSERT(!acknowledged.pending);
    TEST_ASSERT(!mailbox.acknowledge(latest.revision));

    mailbox.publish(QImage());
    const auto clear = mailbox.snapshot();
    TEST_ASSERT(clear.pending);
    TEST_ASSERT(clear.image.isNull());
    TEST_ASSERT(mailbox.acknowledge(clear.revision));

    std::cout << "[TestPreviewFrameMailbox] Publicação, acknowledge obsoleto e clear validados.\n";
    return 0;
}
