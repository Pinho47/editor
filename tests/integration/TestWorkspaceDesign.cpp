// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QHoverEvent>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQmlExpression>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDataStream>
#include <QDir>
#include <QTest>
#include <QSignalSpy>
#include <QFont>
#include <QFontDatabase>
#include <QColor>
#include <QImage>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include "ProjectViewModel.h"
#include "DiagnosticViewModel.h"
#include "VideoPreviewItem.h"
#include "TestMediaFixture.h"

static void require(bool condition, const QString& message) {
    if (!condition) throw std::runtime_error(message.toStdString());
}

static QQuickItem* sceneNamed(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (auto* child : item->childItems()) if (auto* found = sceneNamed(child, name)) return found;
    return nullptr;
}

static QObject* named(QObject* root, const char* name) {
    return root->findChild<QObject*>(QString::fromLatin1(name), Qt::FindChildrenRecursively);
}

static void settle(QQuickWindow* window) {
    window->update();
    QTest::qWait(180);
    QCoreApplication::processEvents();
}

static QString label(QQuickItem* item) {
    return QString::fromLatin1(item->metaObject()->className()) + ":" + item->objectName()
        + ":" + item->property("text").toString().left(45);
}

static void inspect(QQuickItem* item, QQuickWindow* window, int& inspected) {
    if (!item->isVisible() || item->opacity() < 0.01) return;
    const bool control = item->inherits("QQuickControl");
    const bool text = item->inherits("QQuickText");
    if ((control || text) && item->width() > 0 && item->height() > 0) {
        bool timeline = false;
        bool scrollable = false;
        QQuickItem* clip = nullptr;
        for (auto* parent = item->parentItem(); parent; parent = parent->parentItem()) {
            timeline |= parent->objectName() == "timelineScroll";
            scrollable |= parent->inherits("QQuickFlickable") || parent->inherits("QQuickScrollView");
            if (!clip && parent->clip()) clip = parent;
        }
        if (!timeline) {
            const QRectF box = item->mapRectToItem(clip ? clip : window->contentItem(), item->boundingRect());
            const qreal available = clip ? clip->width() : window->width();
            require(box.left() >= -1.5 && box.right() <= available + 1.5,
                QString("Horizontal overflow %1: x=%2..%3 available=%4")
                    .arg(label(item)).arg(box.left()).arg(box.right()).arg(available));
            if (!scrollable) {
                const QRectF scene = item->mapRectToScene(item->boundingRect());
                require(scene.top() >= -1.5 && scene.bottom() <= window->height() + 1.5,
                    QString("Vertical overflow %1: y=%2..%3 height=%4")
                        .arg(label(item)).arg(scene.top()).arg(scene.bottom()).arg(window->height()));
            }
            if (QString::fromLatin1(item->metaObject()->className()).startsWith("DesignButton")) {
                require(item->height() >= 27, "Small button target: " + label(item));
            }
            ++inspected;
        }
    }
    if (item->inherits("QQuickRowLayout")) {
        const auto children = item->childItems();
        for (int i = 0; i < children.size(); ++i) {
            auto* a = children[i];
            if (!a->isVisible() || a->width() < 2 || a->height() < 2) continue;
            for (int j = i + 1; j < children.size(); ++j) {
                auto* b = children[j];
                if (!b->isVisible() || b->width() < 2 || b->height() < 2) continue;
                const QRectF overlap = a->mapRectToItem(item, a->boundingRect()).intersected(b->mapRectToItem(item, b->boundingRect()));
                require(overlap.width() <= 1.5 || overlap.height() <= 1.5,
                    "Overlapping row items: " + label(a) + " / " + label(b));
            }
        }
    }
    for (auto* child : item->childItems()) inspect(child, window, inspected);
}

static double luminance(const QColor& color) {
    auto linear = [](double value) { return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
    return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
}

static void contrast(QObject* theme, const char* foreground, const char* background, double minimum) {
    const double a = luminance(theme->property(foreground).value<QColor>());
    const double b = luminance(theme->property(background).value<QColor>());
    const double ratio = (std::max(a, b) + .05) / (std::min(a, b) + .05);
    require(ratio >= minimum, QString("Contrast %1/%2 = %3").arg(foreground, background).arg(ratio));
}

int main(int argc, char* argv[]) {
    QTemporaryDir temporary;
    qputenv("EDITOR_TEST_SETTINGS_DIR", temporary.path().toUtf8());
    QGuiApplication app(argc, argv);
    QFontDatabase::addApplicationFont(QFileInfo(QString::fromUtf8(EDITOR_MAIN_QML_PATH)).dir().filePath("fonts/Inter.ttf"));
    QFont font("Inter"); font.setPixelSize(11); app.setFont(font);
    QQuickStyle::setStyle("Basic");
    try {
        editor::app::VideoFrameProvider provider;
        editor::app::ProjectViewModel vm(&provider);
        qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic", 1, 0, "DiagnosticViewModel");
        qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview", 1, 0, "VideoPreviewItem");
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("projectVm", &vm);
        engine.rootContext()->setContextProperty("smokeMode", true);
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, &app, [&](const QList<QQmlError>& errors) {
            for (const auto& error : errors) warnings << error.toString();
        });
        const QUrl source = QUrl::fromLocalFile(QString::fromUtf8(EDITOR_MAIN_QML_PATH));
        QQmlComponent component(&engine, source);
        require(component.isReady(), component.errorString());
        std::unique_ptr<QObject> root(component.create());
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        require(window, component.errorString());
        window->setFlag(Qt::Tool, true);
        window->setFlag(Qt::WindowDoesNotAcceptFocus, true);
        window->show();
        QObject* theme = root->property("theme").value<QObject*>();
        require(theme != nullptr, "Main.qml did not expose the shared Theme singleton");
        const QString artifactDir = argc > 1 ? QString::fromLocal8Bit(argv[1]) : temporary.path();
        QDir().mkpath(artifactDir);
        QQmlComponent interactionComponent(&engine);
        interactionComponent.setData(R"QML(
            import QtQuick
            import "controls" as Controls
            Item {
                width: 400; height: 100; z: 10000
                Controls.DesignButton { objectName: "contrastPrimary"; text: "Exportar"; primary: true; width: 160; height: 32 }
                Controls.DesignTrackMenuItem { objectName: "contrastMenu"; text: "Silenciar áudio"; y: 40; width: 200; height: 34 }
                Controls.ThemeNumberField { objectName: "decimalField"; x: 220; width: 100; value: 3; decimals: 2; minimum: -10; maximum: 10 }
                Controls.ThemeNumberField { objectName: "integerField"; x: 220; y: 40; width: 100; value: 3; minimum: -10; maximum: 10 }
            }
        )QML", source);
        std::unique_ptr<QObject> interaction(interactionComponent.create());
        auto* interactionItem = qobject_cast<QQuickItem*>(interaction.get());
        require(interactionItem, interactionComponent.errorString());
        interactionItem->setParentItem(window->contentItem());
        auto* decimalField = named(interaction.get(), "decimalField");
        auto* integerField = named(interaction.get(), "integerField");
        require(decimalField && integerField, "Missing numeric controls");
        QSignalSpy edits(decimalField, SIGNAL(valueEdited(double)));
        require(edits.isValid(), "Missing numeric edit signal");
        for (const QString& input : {QString("5,25"), QString("5.25"), QString("-2,50")}) {
            decimalField->setProperty("text", input);
            require(decimalField->property("acceptableInput").toBool(), "Decimal separator rejected");
            QMetaObject::invokeMethod(decimalField, "editingFinished");
            require(edits.count() == 1, "Numeric edit not committed once");
            require(edits.takeFirst().first().toDouble() == (input.startsWith('-') ? -2.5 : 5.25), "Wrong decimal value");
        }
        decimalField->setProperty("text", "999");
        QMetaObject::invokeMethod(decimalField, "editingFinished");
        require(edits.takeFirst().first().toDouble() == 10, "Range clamp failed");
        decimalField->setProperty("text", "");
        QMetaObject::invokeMethod(decimalField, "editingFinished");
        require(edits.isEmpty() && decimalField->property("text").toString() == "3.00", "Empty edit overwrote the value");
        integerField->setProperty("text", "1.5");
        require(!integerField->property("acceptableInput").toBool(), "Integer field accepted a fraction");
        for (const QString& mode : {QString("dark"), QString("light")}) {
            vm.setThemeMode(mode);
            for (const char* controlName : {"contrastPrimary", "contrastMenu"}) {
                auto* control = qobject_cast<QQuickItem*>(named(interaction.get(), controlName));
                require(control, "Missing contrast control");
                for (int state = 0; state < 4; ++state) {
                    const bool hovered = state == 1 || state == 2;
                    QHoverEvent hover(hovered ? QEvent::HoverEnter : QEvent::HoverLeave,
                        QPointF(60,16), QPointF(60,16), QPointF(-1,-1));
                    QCoreApplication::sendEvent(control, &hover);
                    control->setProperty("down", state == 2);
                    settle(window);
                    if (state == 1) require(control->property("hovered").toBool(), "Hover event did not reach control");
                    auto* background = control->property("background").value<QQuickItem*>();
                    require(background, "Missing control background");
                    const QColor bg = background->property("color").value<QColor>();
                    const QColor surface = bg.alpha() == 0 ? theme->property("panelBackground").value<QColor>() : bg;
                    int labels = 0;
                    const auto texts = control->findChildren<QQuickItem*>();
                    for (auto* text : texts) {
                        if (!text->inherits("QQuickText") || text->property("text").toString().isEmpty()) continue;
                        const QColor fg = text->property("color").value<QColor>();
                        const double a = luminance(fg), b = luminance(surface);
                        const double ratio = (std::max(a,b)+.05)/(std::min(a,b)+.05);
                        require(ratio >= 4.5, QString("Rendered contrast %1 %2 state %3: %4").arg(mode, controlName).arg(state).arg(ratio));
                        ++labels;
                    }
                    require(labels > 0, "No rendered label checked");
                }
            }
        }
        interactionItem->setParentItem(nullptr);
        interaction.reset();
        const auto fixture = test_support::ensureVideoFixture();
        require(!fixture.empty(), "Missing video fixture");
        const QString video = temporary.filePath("captura_com_nome_extenso_para_verificar_quebra_de_linha_e_detalhes_completos_no_tooltip_do_editor_original.mp4");
        require(QFile::copy(QString::fromStdWString(fixture.wstring()), video), "Could not copy fixture");
        const QString audio = temporary.filePath("audio_com_nome_extenso_para_validar_a_biblioteca_e_os_controles_de_volume.wav");
        QFile wave(audio); require(wave.open(QIODevice::WriteOnly), "Could not create WAV");
        QDataStream stream(&wave); stream.setByteOrder(QDataStream::LittleEndian);
        stream.writeRawData("RIFF", 4); stream << quint32(96036); stream.writeRawData("WAVEfmt ", 8);
        stream << quint32(16) << quint16(1) << quint16(1) << quint32(48000) << quint32(96000) << quint16(2) << quint16(16);
        stream.writeRawData("data", 4); stream << quint32(96000); wave.write(QByteArray(96000, 0)); wave.close();
        const QList<QSize> sizes = {{860,560},{1024,640},{1280,720},{1440,900},{1920,1080},{2560,1440}};
        int cases = 0, inspected = 0;
        for (const QString& state : {QString("empty"),QString("video"),QString("audio"),QString("text")}) {
            vm.newProject();
            if (state == "video" || state == "audio") {
                vm.importMedia(state == "video" ? video : audio);
                require(!vm.assets().isEmpty(), "Missing asset after import");
                auto* mediaPanel = named(root.get(), "mediaBinPanel");
                require(mediaPanel, "Missing media panel");
                mediaPanel->setProperty("searchQuery", "no_matching_asset_59301");
                QQmlExpression filteredCount(engine.rootContext(), mediaPanel, "filteredAssets.length");
                require(QTest::qWaitFor([&] { return filteredCount.evaluate().toInt() == 0; }, 1500),
                    "Debounced search did not filter assets: " + mediaPanel->property("searchQuery").toString());
                mediaPanel->setProperty("searchQuery", "");
                require(filteredCount.evaluate().toInt() == vm.assets().size(), "Clearing search did not restore assets immediately");
                vm.addClip(vm.assets().first().toMap().value("id").toString(), vm.firstAvailableTrackIndex(state == "video"), 0);
                if (state == "video") {
                    vm.setClipFadeIn(vm.selectedClipId(), 1.2);
                    vm.setClipFadeOut(vm.selectedClipId(), 1.8);
                }
            } else if (state == "text") {
                vm.addTextClip(QString::fromUtf8("Título com acentos, ç e palavras para testar a tipografia"), 5);
            }
            for (const QString& mode : {QString("dark"), QString("light")}) {
                vm.setThemeMode(mode);
                for (const QSize& size : sizes) {
                    window->resize(size);
                    QMetaObject::invokeMethod(root.get(), "restoreWorkspacePanels");
                    settle(window);
                    const bool wide = size.width() >= 1280;
                    require(root->property("wideWorkspace").toBool() == wide, "Wrong workspace breakpoint");
                    auto* player = qobject_cast<QQuickItem*>(named(root.get(), "playerPanel"));
                    require(player && player->width() >= 459, "Preview was compressed");
                    if (!wide) root->setProperty("activePanel", state == "empty" ? "media" : "inspector");
                    for (const auto* section : {"motionSection", "effectsSection"}) {
                        auto* control = named(root.get(), section);
                        require(control, QString("Missing visual section %1").arg(section));
                        control->setProperty("expanded", state == "video");
                    }
                    settle(window);
                    window->grabWindow().save(artifactDir + "/last-main.png");
                    std::cout << "[Case] " << state.toStdString() << " " << mode.toStdString() << " " << size.width() << "x" << size.height() << " player=" << player->x() << "," << player->width() << " content=" << window->contentItem()->width() << std::endl;
                    inspect(window->contentItem(), window, inspected);
                    for (const auto* background : {"panelBackground","panelHeader","controlBackground","surfaceHover","selectedSurface"}) {
                        for (const auto* foreground : {"textPrimary","textSecondary","textMuted"}) contrast(theme, foreground, background, 4.5);
                    }
                    for (const auto* background : {"actionBackground","actionHover","actionPressed"}) contrast(theme, "actionForeground", background, 4.5);
                    contrast(theme, "controlBorder", "panelBackground", 3.0);
                    const QString name = QString("%1/%2-%3-%4x%5.png").arg(artifactDir,mode,state).arg(size.width()).arg(size.height());
                    const QImage image = window->grabWindow();
                    require(!image.isNull() && image.save(name), "Screenshot failed: " + name);
                    if (!wide && state != "empty") {
                        root->setProperty("activePanel", "media"); settle(window);
                        inspect(window->contentItem(), window, inspected);
                        auto* card = sceneNamed(window->contentItem(), "mediaAssetCard");
                        if (state != "text") require(card && card->isVisible(), "Media tab did not preserve its list");
                        root->setProperty("activePanel", "inspector"); settle(window);
                    }
                    ++cases;
                }
            }
        }
        for (const QString& mode : {QString("dark"),QString("light")}) {
            vm.setThemeMode(mode);
            for (const QSize& size : {QSize(860,560),QSize(1280,720)}) {
                window->resize(size); settle(window);
                for (const auto* dialogName : {"projectPropertiesDialog","exportDialog","hardwareDialog","unsavedChangesDialog","autosaveRecoveryDialog","projectMenu","updatesDialog"}) {
                    auto* dialog = named(root.get(), dialogName);
                    require(dialog, QString("Missing dialog %1").arg(dialogName));
                    QMetaObject::invokeMethod(dialog, "open"); settle(window);
                    inspect(window->contentItem(), window, inspected);
                    const QImage image = window->grabWindow();
                    require(!image.isNull() && image.save(QString("%1/%2-%3-%4.png").arg(artifactDir,mode,QString::fromLatin1(dialogName)).arg(size.width())), "Dialog capture failed");
                    QMetaObject::invokeMethod(dialog, "close"); settle(window);
                }
            }
        }
        require(warnings.isEmpty(), "QML warnings: " + warnings.join("\n"));
        root->setProperty("allowCloseWithoutSaving", true);
        window->close(); root.reset(); vm.shutdown();
        std::cout << "[Design] PASS configurations=" << cases << " checkedItems=" << inspected
                  << " scale=" << qEnvironmentVariable("QT_SCALE_FACTOR").toStdString() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[Design] FAIL " << error.what() << '\n';
        return 1;
    }
}

