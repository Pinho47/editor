// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <QGuiApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest/QTest>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "ProjectViewModel.h"

#ifndef EDITOR_TIMELINE_PANEL_QML_PATH
#define EDITOR_TIMELINE_PANEL_QML_PATH ""
#endif

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

QObject* namedObject(QObject* root, const char* objectName) {
    return root->findChild<QObject*>(QString::fromLatin1(objectName), Qt::FindChildrenRecursively);
}

QQuickItem* namedQuickItem(QQuickItem* root, const QString& objectName) {
    if (!root) return nullptr;
    if (root->objectName() == objectName) return root;
    for (QQuickItem* child : root->childItems()) {
        if (QQuickItem* match = namedQuickItem(child, objectName)) return match;
    }
    return nullptr;
}

void click(QObject* object, const char* description) {
    require(object != nullptr, description);
    const bool invoked = QMetaObject::invokeMethod(object, "click", Qt::DirectConnection);
    require(invoked, "Qt Quick control does not expose click()");
    QCoreApplication::processEvents();
}

void appendU16(QByteArray& bytes, uint16_t value) {
    bytes.append(static_cast<char>(value & 0xff));
    bytes.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray& bytes, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.append(static_cast<char>((value >> shift) & 0xff));
    }
}

QString createWaveformFixture() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint16_t channels = 2;
    constexpr uint32_t sampleCount = sampleRate * 2;
    QByteArray bytes;
    bytes.reserve(static_cast<int>(44 + sampleCount * channels * sizeof(int16_t)));
    bytes.append("RIFF", 4);
    appendU32(bytes, 36 + sampleCount * channels * sizeof(int16_t));
    bytes.append("WAVEfmt ", 8);
    appendU32(bytes, 16);
    appendU16(bytes, 1);
    appendU16(bytes, channels);
    appendU32(bytes, sampleRate);
    appendU32(bytes, sampleRate * channels * sizeof(int16_t));
    appendU16(bytes, channels * sizeof(int16_t));
    appendU16(bytes, 16);
    bytes.append("data", 4);
    appendU32(bytes, sampleCount * channels * sizeof(int16_t));

    constexpr double pi = 3.14159265358979323846;
    for (uint32_t sample = 0; sample < sampleCount; ++sample) {
        const int16_t value = sample < sampleRate
            ? static_cast<int16_t>(std::sin(2.0 * pi * 440.0 * sample / sampleRate) * 16384.0)
            : 0;
        appendU16(bytes, static_cast<uint16_t>(value));
        appendU16(bytes, static_cast<uint16_t>(value));
    }

    static QTemporaryDir directory;
    if (!directory.isValid()) return {};
    const QString path = directory.filePath(QStringLiteral("timeline-waveform.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return {};
    return path;
}

bool waitForWaveform(editor::app::ProjectViewModel& projectVm, const QString& assetId) {
    QElapsedTimer timeout;
    timeout.start();
    while (!projectVm.audioWaveforms().contains(assetId) && timeout.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return projectVm.audioWaveforms().contains(assetId);
}

}  

int main(int argc, char* argv[]) {
    QQuickStyle::setStyle("Basic");
    QGuiApplication app(argc, argv);
    try {
        const QString qmlPath = argc >= 2
            ? QString::fromLocal8Bit(argv[1])
            : QString::fromUtf8(EDITOR_TIMELINE_PANEL_QML_PATH);
        require(!qmlPath.isEmpty(), "TimelinePanel.qml path was not configured");
        editor::app::VideoFrameProvider frameProvider;
        editor::app::ProjectViewModel projectVm(&frameProvider);

        const QString waveformPath = createWaveformFixture();
        require(!waveformPath.isEmpty(), "Could not create the audio waveform fixture");
        projectVm.importMedia(waveformPath);
        const QString waveformAssetId = projectVm.assets().first().toMap().value("id").toString();
        int audioTrackIndex = -1;
        const QVariantList initialTracks = projectVm.tracks();
        for (const QVariant& trackValue : initialTracks) {
            const QVariantMap track = trackValue.toMap();
            if (track.value("type").toString() == QStringLiteral("audio")) {
                audioTrackIndex = track.value("index").toInt();
                break;
            }
        }
        require(audioTrackIndex >= 0, "Project has no audio track for the waveform fixture");
        projectVm.addClip(waveformAssetId, audioTrackIndex, 0.0);
        require(waitForWaveform(projectVm, waveformAssetId),
                "Audio waveform worker did not publish peaks to the ViewModel");

        QQmlEngine engine;
        engine.rootContext()->setContextProperty("projectVm", &projectVm);
        QObject::connect(&engine, &QQmlEngine::warnings, &app,
                         [](const QList<QQmlError>& errors) {
                             for (const auto& error : errors) {
                                 std::cerr << "[QML] " << error.toString().toStdString() << '\n';
                             }
                         });

        QQuickWindow window;
        window.setWidth(860);
        window.setHeight(520);

        QQmlComponent component(&engine, QUrl::fromLocalFile(qmlPath));
        if (!component.isReady()) {
            std::cerr << component.errorString().toStdString() << '\n';
            throw std::runtime_error("TimelinePanel.qml failed to load");
        }
        std::unique_ptr<QObject> rootObject(component.create());
        if (!rootObject) {
            std::cerr << component.errorString().toStdString() << '\n';
            throw std::runtime_error("TimelinePanel.qml failed to create");
        }
        auto* rootItem = qobject_cast<QQuickItem*>(rootObject.get());
        require(rootItem != nullptr, "TimelinePanel root is not a QQuickItem");

        rootItem->setParentItem(window.contentItem());
        rootItem->setWidth(860);
        rootItem->setHeight(520);
        QCoreApplication::processEvents();

        QObject* waveformCanvas = namedQuickItem(rootItem, QStringLiteral("audioWaveformCanvas"));
        require(waveformCanvas && waveformCanvas->property("visible").toBool()
                    && waveformCanvas->property("width").toDouble() > 0.0,
                "Audio clip did not show its waveform in the real TimelinePanel.qml");
        if (const char* grabPath = std::getenv("EDITOR_GRAB_WAVEFORM")) {
            window.show();
            QCoreApplication::processEvents();
            window.grabWindow().save(QString::fromUtf8(grabPath));
        }

        QObject* timelineScroll = namedObject(rootObject.get(), "timelineScroll");
        require(timelineScroll != nullptr,
                "Timeline scroll area is missing from the QML tree");

        const double sequenceDuration = projectVm.totalDurationSeconds();
        const double zoomBeforeFit = rootItem->property("pixelsPerSecond").toDouble();
        require(QMetaObject::invokeMethod(rootObject.get(), "fitTimelineToContent", Qt::DirectConnection),
                "Timeline fit operation is missing from the panel");
        const double zoomAfterFit = rootItem->property("pixelsPerSecond").toDouble();
        const double usableTimelineWidth = timelineScroll->property("width").toDouble() - 128.0 - 28.0;
        QObject* timelineFlickable = timelineScroll->property("contentItem").value<QObject*>();
        require(sequenceDuration > 0.0 && zoomAfterFit > zoomBeforeFit,
                "Fit timeline did not zoom out to include the sequence");
        require(sequenceDuration * zoomAfterFit <= usableTimelineWidth + 1.0,
                "Fit timeline left sequence content outside the visible timeline area");
        require(timelineFlickable && timelineFlickable->property("contentX").toDouble() == 0.0,
                "Fit timeline did not return the timeline to the sequence start");

        rootItem->setWidth(1280);
        window.setWidth(1280);
        QCoreApplication::processEvents();
        const double wideSequenceDuration = projectVm.totalDurationSeconds();
        require(QMetaObject::invokeMethod(rootObject.get(), "fitTimelineToContent", Qt::DirectConnection),
                "Wide timeline fit operation is missing from the panel");
        const double wideZoom = rootItem->property("pixelsPerSecond").toDouble();
        const double wideUsableTimelineWidth = timelineScroll->property("width").toDouble() - 128.0 - 28.0;
        require(wideSequenceDuration * wideZoom <= wideUsableTimelineWidth + 1.0
                    && timelineFlickable->property("contentX").toDouble() == 0.0,
                "Fit timeline did not frame the sequence at 1280 px");

        window.show();
        QCoreApplication::processEvents();

        auto* canvas = qobject_cast<QQuickItem*>(namedObject(rootObject.get(), "timelineCanvas"));
        require(canvas != nullptr, "Timeline canvas missing in TimelinePanel.qml");
        const int headerWidth = rootItem->property("headerWidth").toInt();
        const double pressedZoom = rootItem->property("pixelsPerSecond").toDouble();
        const QPointF emptyLocal(static_cast<double>(headerWidth) + 500.0, 60.0);
        const QPoint emptyOnWindow = canvas->mapToItem(window.contentItem(), emptyLocal).toPoint();

        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();
        require(!rootItem->property("emptyPillVisible").toBool(),
                "Left press in empty timeline area must not anchor the floating add-text button");
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();

        QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();
        require(rootItem->property("emptyPillVisible").toBool(),
                "Floating add-text button did not appear after right-pressing empty timeline area inside a track row");
        QTest::mouseRelease(&window, Qt::RightButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();

        const double rowPillTime = rootItem->property("emptyPillTime").toDouble();
        require(std::abs(rowPillTime - (emptyLocal.x() - static_cast<double>(headerWidth)) / pressedZoom) < 0.02,
                "Floating add-text button anchored at the wrong timeline time inside the track row");

        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();
        require(!rootItem->property("emptyPillVisible").toBool(),
                "Left press in empty timeline area must hide the floating add-text button");
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();

        QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();
        require(rootItem->property("emptyPillVisible").toBool(),
                "Floating add-text button did not reappear after right-pressing empty timeline area");
        QTest::mouseRelease(&window, Qt::RightButton, Qt::NoModifier, emptyOnWindow);
        QCoreApplication::processEvents();

        const int tracksCount = static_cast<int>(projectVm.tracks().toList().size());
        const double belowTracksY = 28.0 + static_cast<double>(tracksCount) * 60.0 + 15.0;
        if (canvas->height() > belowTracksY + 10.0) {
            const QPointF belowLocal(static_cast<double>(headerWidth) + 500.0, belowTracksY);
            const QPoint belowOnWindow = canvas->mapToItem(window.contentItem(), belowLocal).toPoint();
            QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, belowOnWindow);
            QCoreApplication::processEvents();
            require(rootItem->property("emptyPillVisible").toBool(),
                    "Floating add-text button did not appear after right-pressing empty timeline area below the tracks");
            QTest::mouseRelease(&window, Qt::RightButton, Qt::NoModifier, belowOnWindow);
            QCoreApplication::processEvents();
            std::cout << "[TestTimelinePanelUi] Botao flutuante de texto: ancora com botao direito no canvas: OK\n";
        }

        auto* pillButton = qobject_cast<QQuickItem*>(
            namedObject(rootObject.get(), "timelineEmptyAddTextButton"));
        require(pillButton != nullptr && pillButton->isVisible(),
                "timelineEmptyAddTextButton missing after empty area press");
        const QPoint buttonOnWindow = pillButton
            ->mapToItem(window.contentItem(),
                        QPointF(pillButton->width() / 2.0, pillButton->height() / 2.0))
            .toPoint();
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, buttonOnWindow);
        QCoreApplication::processEvents();
        require(!rootItem->property("emptyPillVisible").toBool(),
                "Floating add-text button stayed visible after adding the text clip");
        require(projectVm.isSelectedClipText(),
                "Text clip inserted by the floating button was not selected");

        const double pillTime = rootItem->property("emptyPillTime").toDouble();

        bool insertionVerified = false;
        const QVariantList finalTracks = projectVm.tracks();
        for (const QVariant& trackValue : finalTracks) {
            const QVariantList clips = trackValue.toMap().value("clips").toList();
            for (const QVariant& clipValue : clips) {
                const QVariantMap clip = clipValue.toMap();
                if (clip.value("isText").toBool()
                        && clip.value("textContent").toString() == QStringLiteral("SEU TÍTULO AQUI")) {
                    require(std::abs(clip.value("startSeconds").toDouble() - pillTime) < 0.001,
                            "Text clip inserted at the wrong timeline time by the floating button");
                    require(std::abs(clip.value("durationSeconds").toDouble() - 3.0) < 0.001,
                            "Text clip inserted by the floating button has the wrong duration");
                    insertionVerified = true;
                    break;
                }
            }
            if (insertionVerified) break;
        }
        require(insertionVerified,
                "Floating add-text button did not insert a text clip into the timeline");
        std::cout << "[TestTimelinePanelUi] Botao flutuante de texto: clipe inserido e selecionado: OK\n";

        std::cout << "[TestTimelinePanelUi] Fit-to-sequence zoom at 860/1280 px and audio waveform: OK\n";
        projectVm.shutdown();
        window.close();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestTimelinePanelUi] " << error.what() << '\n';
        return 1;
    }
}
