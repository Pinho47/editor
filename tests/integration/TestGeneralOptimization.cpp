// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QFile>
#include <QElapsedTimer>
#include <QThread>
#include <QPersistentModelIndex>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include "ProjectViewModel.h"
#include "DerivedMediaCache.h"
#include "BackgroundMedia.h"
#include "timeline/ProjectDelta.h"
#include "../TestMediaFixture.h"
using namespace editor;
namespace {
bool waitFor(const std::function<bool()>& ready,int ms=10000) {
    QElapsedTimer timer; timer.start();
    while(!ready() && timer.elapsed()<ms) { QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(1); }
    return ready();
}
core::RationalTime at(double seconds) { return core::RationalTime::fromSeconds(seconds,core::Rational(1,120000)); }
void verifyDeltaAndVirtualization() {
    timeline::Project before("large"); auto& clips=before.activeSequence().tracks[0].clips;
    for(int i=0;i<10000;++i) {
        timeline::ClipInstance clip; clip.id="clip-"+std::to_string(i); clip.timelineStart=at(i*2);
        clip.duration=at(2); clip.isText=true; clip.textContent="title"; clips.push_back(clip);
    }
    auto after=before; after.activeSequence().tracks[0].clips[5000].positionX=42;
    timeline::ProjectDelta delta(before,after);
    assert(delta.memoryCost()<16384);
    auto restored=after; delta.apply(restored,false); assert(restored.toJson()==before.toJson());
    delta.apply(restored,true); assert(restored.toJson()==after.toJson());
    auto structural=after;
    auto& changed=structural.activeSequence().tracks[0].clips;
    changed.erase(changed.begin()+30); auto added=changed.front(); added.id="new"; changed.insert(changed.begin()+7,added);
    timeline::ProjectDelta structuralDelta(after,structural);
    restored=structural; structuralDelta.apply(restored,false); assert(restored.toJson()==after.toJson());
    structuralDelta.apply(restored,true); assert(restored.toJson()==structural.toJson());
    app::TimelineTrackModel model;
    QVariantList rows;
    for(const auto& clip:clips) rows.append(QVariantMap{{"id",QString::fromStdString(clip.id)},
        {"startSeconds",clip.timelineStart.toSeconds()},{"endSeconds",clip.timelineEnd().toSeconds()}});
    const QVariantList tracks{QVariantMap{{"id","track"},{"clips",rows}}};
    model.setViewport(0,30,{},{}); model.syncTracks(tracks);
    auto* child=qvariant_cast<QAbstractItemModel*>(model.data(model.index(0),Qt::UserRole).toMap()["clipsModel"]);
    assert(child && child->rowCount()<25);
    QPersistentModelIndex stable(child->index(3,0));
    auto modified=rows; auto entry=modified[3].toMap(); entry["name"]="changed"; modified[3]=entry;
    model.syncTracks({QVariantMap{{"id","track"},{"clips",modified}}});
    assert(stable.isValid() && stable.data(Qt::UserRole).toMap()["name"]=="changed");
    model.setViewport(10000,10030,"clip-0",{});
    assert(child->rowCount()<25);
    bool pinned=false; for(int i=0;i<child->rowCount();++i) pinned |= child->data(child->index(i,0),Qt::UserRole).toMap()["id"]=="clip-0";
    assert(pinned);
    std::cout<<"deltaBytes="<<delta.memoryCost()<<", visibleRows="<<child->rowCount()<<" for 10000 clips\n";
}
}
int main(int argc,char** argv) {
    QTemporaryDir settings; qputenv("EDITOR_TEST_SETTINGS_DIR",settings.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    QStandardPaths::setTestModeEnabled(true); QGuiApplication application(argc,argv);
    verifyDeltaAndVirtualization();
    const auto media=test_support::ensureVideoFixture(); assert(!media.empty());
    const QString source=QString::fromStdU16String(media.u16string());
    const auto key=app::DerivedMediaCache::sourceKey(source,"test"); assert(key.size()==64);
    assert(app::DerivedMediaCache::path("../escape","json").isEmpty());
    if(app::DerivedMediaCache::canGenerate()) {
        assert(app::DerivedMediaCache::write(key,"json","cache-test"));
        assert(app::DerivedMediaCache::read(key,"json")=="cache-test");
        std::atomic_bool canceled{false},paused{false};
        const auto proxy=app::generateVideoProxy(source,canceled,paused); assert(proxy);
        media::DecodeSession original,derived;
        assert(original.open(media,nullptr,false)); assert(derived.open(std::filesystem::path(proxy.value().toStdU16String()),nullptr,false));
        QImage a(320,180,QImage::Format_RGBA8888),b(a.size(),a.format());
        core::RationalTime ta,tb; int count=0;
        while(true) {
            const auto ra=original.readNextVideoFrameDirect(320,180,a.bits(),a.bytesPerLine(),ta);
            const auto rb=derived.readNextVideoFrameDirect(320,180,b.bits(),b.bytesPerLine(),tb);
            assert(ra && rb && ra.value()==rb.value()); if(!ra.value()) break;
            assert(std::abs(ta.toSeconds()-tb.toSeconds())<.002); ++count;
        }
        assert(count==360);
        canceled.store(true); const auto interrupted=app::generateVideoProxy(source,canceled,paused);
        assert(interrupted);
    }
    app::ProjectViewModel vm;
    vm.setPrioritizePreviewFluency(false);
    vm.setTimelineViewport(0,20); vm.importMediaAsync(source);
    assert(waitFor([&] { return !vm.ioBusy(); })); assert(vm.assets().size()==1);
    vm.addClip(vm.assets().first().toMap()["id"].toString(),0,0);
    vm.requestMediaThumbnail(vm.assets().first().toMap()["id"].toString());
    vm.seek(.5); vm.play(); assert(waitFor([&] { return !vm.playbackBuffering(); }));
    QElapsedTimer playing; playing.start(); waitFor([&] { return playing.elapsed()>100; }); vm.pause();
    const auto resumes=vm.previewStatistics()["resumes"].toULongLong();
    vm.play(); assert(waitFor([&] { return !vm.playbackBuffering(); })); vm.pause();
    assert(vm.previewStatistics()["resumes"].toULongLong()>resumes);
    assert(vm.previewStatistics()["dropped"].toULongLong()==0);
    vm.setPrioritizePreviewFluency(true); assert(vm.prioritizePreviewFluency()); vm.setPrioritizePreviewFluency(false);
    const QString path=settings.filePath("saved.editorproj");
    vm.saveProjectAsync(path); assert(waitFor([&] { return !vm.ioBusy(); })); assert(!vm.hasUnsavedChanges());
    vm.newProject(); vm.loadProjectAsync(path); assert(waitFor([&] { return !vm.ioBusy(); })); assert(vm.assets().size()==1);
    vm.saveCurrentProjectAsync(); assert(waitFor([&] { return !vm.ioBusy(); }));
    vm.importMediaAsync(source); vm.newProject(); assert(waitFor([&] { return !vm.ioBusy(); })); assert(vm.assets().isEmpty());
    vm.importMedia(source); vm.preparePreviewMedia();
    assert(vm.waveformForZoom("missing",40).isEmpty());
    assert(vm.waveformSlice("missing",0,1,100).isEmpty());
    vm.clearDerivedCache();
    vm.shutdown();
    std::cout<<"[TestGeneralOptimization] virtual timeline, compact undo, proxies, async I/O, resume and cancellation OK\n";
    return 0;
}
