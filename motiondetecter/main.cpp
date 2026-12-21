#include "mainwindow.h"
#include "modules/ui/pages/PlaybackPage.h"
#include "modules/ui/pages/RealtimePage.h"
#include "modules/ui/theme/Theme.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QPushButton>
#include <cstdio>
#include <memory>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("MotionDetector");
    // Keep the existing settings location when changing the displayed product name.
    QCoreApplication::setApplicationName("PoseLab-UI");
    QGuiApplication::setApplicationDisplayName("motionDetecter");
    QCoreApplication::setApplicationVersion("0.6.0");
    ui::applyTheme(app);

    QCommandLineParser parser;
    parser.setApplicationDescription("motionDetecter · 实时动作捕捉、姿态分析与录像管理");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"data-dir", "配置与会话数据目录", "directory"});
    parser.addOption({"page", "启动页 1~6", "number", "1"});
    parser.addOption({"recording", "启动时打开本地视频或已归档录像", "file"});
    parser.addOption({"video-input", "启动时打开本地视频进行姿态识别", "file"});
    parser.addOption({"start-onnx", "本地视频出帧后启动已配置的 ONNX 姿态模型"});
    parser.process(app);

    if (parser.isSet("start-onnx") && !parser.isSet("video-input")) {
        std::fprintf(stderr, "--start-onnx 需要与 --video-input 一起使用\n");
        return 2;
    }
    if (parser.isSet("video-input") && parser.isSet("recording")) {
        std::fprintf(stderr, "--video-input 与 --recording 不能同时使用\n");
        return 2;
    }

    MainWindow window(parser.value("data-dir"));
    window.navigate(static_cast<ui::PageId>(qBound(1, parser.value("page").toInt(), 6) - 1));
    window.show();

    if (parser.isSet("video-input")) {
        auto *page = window.findChild<ui::RealtimePage *>();
        if (parser.isSet("start-onnx")) {
            auto started = std::make_shared<bool>(false);
            QObject::connect(page->camera, &camera::ICameraSource::connectionStateChanged, &window,
                             [&, started](camera::ConnectionState state) {
                                 if (state == camera::ConnectionState::Streaming && !*started) {
                                     *started = true;
                                     window.findChild<QPushButton *>("startOnnxPose")->click();
                                 }
                             });
        }
        if (!page->openVideoFile(parser.value("video-input"))) return 2;
        window.navigate(ui::PageId::Realtime);
    }
    if (parser.isSet("recording")) {
        window.navigate(ui::PageId::Playback);
        window.findChild<ui::PlaybackPage *>()->openRecording(parser.value("recording"));
    }
    return app.exec();
}
