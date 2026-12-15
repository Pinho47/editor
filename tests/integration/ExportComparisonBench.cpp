// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cmath>
#include <iostream>
#include "ProjectViewModel.h"
#ifdef _WIN32
#include <windows.h>
#endif

static double processCpuSeconds() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        const auto value=[](FILETIME t) { return (static_cast<quint64>(t.dwHighDateTime)<<32)|t.dwLowDateTime; };
        return (value(kernel)+value(user))/1.0e7;
    }
#endif
    return 0;
}
int main(int argc,char** argv) {
    QTemporaryDir settings;
    qputenv("EDITOR_TEST_SETTINGS_DIR",settings.path().toUtf8());
    QGuiApplication app(argc,argv);
    if(argc!=6) { std::cerr<<"Usage: input.mp4 output.mp4 software|nvidia result.json project.editorproj\n"; return 2; }
    const QString input=QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    const QString output=QFileInfo(QString::fromLocal8Bit(argv[2])).absoluteFilePath();
    const QString backend=QString::fromLocal8Bit(argv[3]);
    const QString resultFile=QString::fromLocal8Bit(argv[4]);
    const QString projectFile=QString::fromLocal8Bit(argv[5]);
    int bitrateMbps=50;
    int width=3840, height=2160;
    double fps=60;
    if(const auto text=qEnvironmentVariable("EDITOR_BENCH_WIDTH"); !text.isEmpty()) width=text.toInt();
    if(const auto text=qEnvironmentVariable("EDITOR_BENCH_HEIGHT"); !text.isEmpty()) height=text.toInt();
    if(const auto text=qEnvironmentVariable("EDITOR_BENCH_FPS"); !text.isEmpty()) fps=text.toDouble();
    if(const auto text=qEnvironmentVariable("EDITOR_BENCH_BITRATE"); !text.isEmpty()) {
        const int parsed=text.toInt();
        if(parsed>=1 && parsed<=3000) bitrateMbps=parsed;
    }
    QString codec="h264";
    if(const auto text=qEnvironmentVariable("EDITOR_BENCH_CODEC"); !text.isEmpty()) codec=text;
    if((backend!="software" && backend!="nvidia" && backend!="auto" && backend!="amd" && backend!="intel")
        || width<2 || height<2 || !std::isfinite(fps) || fps<1 || fps>120 || !QFileInfo::exists(input)
        || QFileInfo::exists(output) || QFileInfo::exists(output+".part.mp4")) {
        std::cerr<<"Invalid input/backend or output already exists\n"; return 2;
    }
    editor::app::ProjectViewModel vm;
    QJsonObject result{{"phase","preparing"},{"input",input},{"output",output},{"backend",backend},
        {"width",width},{"height",height},{"fps",fps},{"bitrate_mbps",bitrateMbps},{"codec",codec},
        {"pid",static_cast<double>(QCoreApplication::applicationPid())}};
    QElapsedTimer wall;
    double cpuStart=0;
    QString encoder;
    auto save=[&] {
        result["fraction"]=vm.exportProgress();
        result["status"]=vm.exportStatus();
        result["elapsed_seconds"]=wall.isValid()?wall.nsecsElapsed()/1.0e9:0;
        result["used_encoder"]=encoder;
        const auto bytes=QJsonDocument(result).toJson();
        for(int attempt=0;attempt<3;++attempt) {
            QSaveFile file(resultFile);
            if(file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit()) return;
            QThread::msleep(10);
        }
        std::cerr<<"Could not persist measurement JSON"<<std::endl;
    };
    save();
    if(QFileInfo::exists(projectFile)) vm.loadProject(projectFile);
    else {
        vm.applyProjectSettings(width,height,fps,bitrateMbps,false);
        vm.importMedia(input);
        if(vm.assets().size()!=1) { std::cerr<<"Media import failed\n"; return 3; }
        vm.addClip(vm.assets().first().toMap().value("id").toString(),vm.firstAvailableTrackIndex(true),0);
        vm.saveProject(projectFile);
    }
    if(vm.assets().size()!=1 || vm.totalDurationSeconds()<1) { std::cerr<<"Invalid comparison project\n"; return 3; }
    const QString assetId=vm.assets().first().toMap().value("id").toString();
    QElapsedTimer preparing; preparing.start();
    const bool hasAudio=vm.assets().first().toMap().value("hasAudio").toBool();
    while(hasAudio && !vm.audioWaveforms().contains(assetId) && preparing.elapsed()<120000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,50); QThread::msleep(10);
    }
    if(hasAudio && !vm.audioWaveforms().contains(assetId)) { std::cerr<<"Waveform preparation timeout\n"; return 4; }
    result["source_duration_seconds"]=vm.totalDurationSeconds();
    result["expected_frames"]=static_cast<double>(std::ceil(vm.totalDurationSeconds()*fps));
    int loggedPercent=-1;
    QObject::connect(&vm,&editor::app::ProjectViewModel::exportProgressChanged,&app,[&] {
        if(vm.exportStatus().startsWith("Codificando com:")) encoder=vm.exportStatus().mid(16).trimmed();
        const int percent=static_cast<int>(vm.exportProgress()*100);
        if(percent!=loggedPercent) {
            loggedPercent=percent;
            std::cout<<"[ExportComparison] "<<backend.toStdString()<<" "<<percent<<"% "
                <<(wall.isValid()?wall.elapsed()/1000.0:0)<<" s "<<encoder.toStdString()<<std::endl;
            save();
        }
    });
    QTimer progress;
    progress.setInterval(1000);
    QObject::connect(&progress,&QTimer::timeout,&app,save);
    QObject::connect(&vm,&editor::app::ProjectViewModel::exportFinished,&app,[&](bool success,const QString& message) {
        progress.stop();
        result["phase"]=success?"complete":"failed";
        result["success"]=success;
        result["can_retry_on_cpu"]=vm.exportCanRetryOnCpu();
        result["message"]=message;
        result["render_seconds"]=vm.exportElapsedSeconds();
        result["process_cpu_seconds"]=processCpuSeconds()-cpuStart;
        result["output_bytes"]=static_cast<double>(QFileInfo(output).size());
        const QString expectedName=backend=="software" ? "Software" : backend=="nvidia" ? "NVIDIA NVENC"
            : backend=="amd" ? "AMD AMF" : backend=="intel" ? "Intel Quick Sync" : "";
        const bool expected=expectedName.isEmpty() || encoder.contains(expectedName);
        result["expected_encoder_verified"]=expected;
        save();
        std::cout<<"[ExportComparison] finished success="<<success<<" seconds="<<vm.exportElapsedSeconds()
                 <<" encoder="<<encoder.toStdString()<<std::endl;
        QTimer::singleShot(0,&app,[&,success,expected] { vm.shutdown(); app.exit(success&&expected?0:5); });
    });
    QTimer::singleShot(0,&app,[&] {
        result["phase"]="exporting"; cpuStart=processCpuSeconds(); wall.start(); progress.start();
        save(); vm.startExportWithOptions(output,width,height,fps,bitrateMbps,codec,backend);
    });
    return app.exec();
}
