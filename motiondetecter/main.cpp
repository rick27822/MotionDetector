#include "mainwindow.h"
#include "modules/ui/pages/PlaybackPage.h"
#include "modules/ui/pages/RealtimePage.h"
#include "modules/ui/theme/Theme.h"
#include "../modules/analysis/ActionScoring.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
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
    parser.setApplicationDescription("motionDetecter · 相机、MP4 录制回放与 YOLOv8-pose 姿态；模型和运行库需配置");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"data-dir", "独立配置与会话数据库目录", "directory"});
    parser.addOption({"capture", "生成六页1440×900验收截图并退出", "directory"});
    parser.addOption({"export-samples", "将样例CSV和HTML写入目录并退出", "directory"});
    parser.addOption({"scenario",
                      "验收场景 "
                      "normal/disconnected/empty/connection-error/config-error/recording-error/"
                      "export-error/loading",
                      "name", "normal"});
    parser.addOption({"replay", "按原始时间间隔回放姿态JSON或角度JSONL，联调P1提示", "file"});
    parser.addOption({"replay-report", "回放结束后写入JSON结果和同名PNG截图并退出", "file"});
    parser.addOption({"page", "启动页1~6", "number", "1"});
    parser.addOption({"recording", "在 P4 打开本地视频或程序录像", "file"});
    parser.addOption({"verify-recording", "验收模式：归档录像、导出报告并退出（来源未核验）", "file"});
    parser.addOption({"verify-output", "录像验收输出目录，需与verify-recording一起使用", "directory"});
    parser.addOption({"score-view", "录像验收时计算工程评分：side/oblique/front", "view"});
    parser.addOption({"video-input", "在P1打开本地视频进行识别", "file"});
    parser.addOption({"start-onnx", "本地视频出帧后启动已配置的真实ONNX模型"});
    parser.process(app);
    if(parser.isSet("score-view") && (!parser.isSet("verify-recording") ||
       !QStringList{"side","oblique","front"}.contains(parser.value("score-view")))) {
        std::fprintf(stderr,"--score-view 需搭配 --verify-recording，视角为 side/oblique/front\n");return 2;
    }
    if ((parser.isSet("start-onnx") && !parser.isSet("video-input")) ||
        (parser.isSet("video-input") && (parser.isSet("capture") || parser.isSet("export-samples") ||
          parser.isSet("verify-recording") || parser.isSet("replay") || parser.isSet("recording")))) {
        std::fprintf(stderr,"本地视频识别请单独运行，--start-onnx需搭配--video-input\n"); return 2;
    }
    if (parser.isSet("verify-recording") != parser.isSet("verify-output") ||
        (parser.isSet("verify-recording") && (parser.isSet("capture") || parser.isSet("export-samples") ||
                                            parser.isSet("replay") || parser.isSet("recording")))) {
        std::fprintf(stderr, "录像验收需同时指定 --verify-recording 和 --verify-output，并单独运行\n");
        return 2;
    }
    if ((parser.isSet("replay-report") && !parser.isSet("replay")) ||
        (parser.isSet("replay") && (parser.isSet("capture") || parser.isSet("export-samples")))) {
        std::fprintf(stderr, "回放报告需要 --replay，且回放不能与样例截图/导出同时使用\n");
        return 2;
    }
    QTemporaryDir captureData;
    QString data = parser.value("data-dir");
    if ((parser.isSet("capture") || parser.isSet("export-samples") || parser.isSet("verify-recording")) && data.isEmpty())
        data = captureData.path();
    MainWindow w(data);
    w.setScenario(parser.value("scenario"));
    w.navigate(static_cast<ui::PageId>(qBound(1, parser.value("page").toInt(), 6) - 1));
    w.show();
    if (parser.isSet("video-input")) {
        auto page=w.findChild<ui::RealtimePage *>();
        if (parser.isSet("start-onnx")) {
            auto started=std::make_shared<bool>(false);
            QObject::connect(page->camera,&camera::ICameraSource::connectionStateChanged,&w,
                [&,started](camera::ConnectionState state) {
                    if (state==camera::ConnectionState::Streaming && !*started) {
                        *started=true; w.findChild<QPushButton *>("startOnnxPose")->click();
                    }
                });
        }
        if (!page->openVideoFile(parser.value("video-input"))) return 2;
        w.navigate(ui::PageId::Realtime);
    }
    if (parser.isSet("verify-recording")) {
        const auto output = QDir(parser.value("verify-output")).absolutePath();
        if (!QDir().mkpath(output)) return 2;
        auto count = std::make_shared<int>(0);
        QObject::connect(w.sessions(), &ui::SessionController::feedback, &app, [&](const QString &message, bool ok) {
            if (!ok) { std::fprintf(stderr, "%s\n", qPrintable(message)); app.exit(2); }
        });
        QObject::connect(w.sessions(), &ui::SessionController::exportFinished, &app,
                         [&, output, count](const QString &, bool ok) {
            if (!ok) { app.exit(2); return; }
            if (++*count != (parser.isSet("score-view") ? 4 : 3)) return;
            const auto session = w.sessions()->current();
            if (!session || !session->archived) { app.exit(2); return; }
            const auto document = session->document;
            w.navigate(ui::PageId::Analysis);
            QImage screenshot(w.centralWidget()->size(), QImage::Format_ARGB32_Premultiplied);
            screenshot.fill(Qt::transparent); w.centralWidget()->render(&screenshot);
            QJsonObject result{{"id", session->id}, {"sourceKind", session->sourceKind},
                {"frames", document["frames"].toArray().size()}, {"poses", document["poses"].toArray().size()},
                {"metrics", document["metrics"]}, {"configFile", w.settings()->configFile()},
                {"qtLibraryPaths", QJsonArray::fromStringList(QCoreApplication::libraryPaths())},
                {"liveCameraVerified", false}};
            QFile report(QDir(output).filePath("session-check.json"));
            if (!screenshot.save(QDir(output).filePath("analysis.png")) || !report.open(QFile::WriteOnly)) {
                app.exit(2); return;
            }
            const auto bytes = QJsonDocument(result).toJson();
            if (report.write(bytes) != bytes.size()) { app.exit(2); return; }
            std::printf("Session verified: %s; %lld frames; CSV/HTML/Markdown exported\n",
                        qPrintable(session->id), static_cast<long long>(session->samples.size()));
            app.quit();
        });
        auto exportCurrent=[&,output] {
            w.sessions()->exportSample(QDir(output).filePath("angles.csv"), true);
            w.sessions()->exportSample(QDir(output).filePath("report.html"), false);
            w.sessions()->exportReport(QDir(output).filePath("report.md"), "markdown");
            if(parser.isSet("score-view"))w.sessions()->exportScores(QDir(output).filePath("scores.csv"));
        };
        QObject::connect(w.sessions(), &ui::SessionController::archiveImported, &app, [&,exportCurrent](const QString &) {
            if(parser.isSet("score-view")) {
                auto rule=motion::defaultActionScoringRule();rule["view"]=parser.value("score-view");
                if(!w.sessions()->scoreCurrent(rule))app.exit(2);
            } else exportCurrent();
        });
        QObject::connect(w.sessions(),&ui::SessionController::scoringFinished,&app,[&,exportCurrent](const QString &,bool ok) {
            if(parser.isSet("score-view")) {if(ok)exportCurrent();else app.exit(2);}
        });
        QTimer::singleShot(20000, &app, [&] { std::fprintf(stderr, "录像验收超时\n"); app.exit(2); });
        w.sessions()->importRecording(parser.value("verify-recording"));
    }
    if (parser.isSet("recording")) {
        w.navigate(ui::PageId::Playback);
        w.findChild<ui::PlaybackPage *>()->openRecording(parser.value("recording"));
    }
    if (parser.isSet("replay")) {
        if (parser.isSet("replay-report")) {
            QObject::connect(w.replay(), &ui::PoseReplay::finished, &w, [&] {
                QTimer::singleShot(0, &w, [&] {
                    const auto &r = w.realtime()->result();
                    const auto token = w.realtime()->sessionId();
                    const QString output = parser.value("replay-report");
                    const QString screenshot = output + ".png";
                    QJsonObject result{{"source", "pose-file-replay"},
                                       {"realtimeService", "chenyifu-week03"},
                                       {"sessionId", token},
                                       {"completedReps", double(r.completedReps)},
                                       {"message", QString::fromStdString(r.message)},
                                       {"hintCode", int(r.code)},
                                       {"droppedFrames", double(w.realtime()->droppedFrames())},
                                       {"screenshot", screenshot},
                                       {"liveCameraVerified", false}};
                    QImage image(w.centralWidget()->size(), QImage::Format_ARGB32_Premultiplied);
                    image.fill(Qt::transparent);
                    w.centralWidget()->render(&image);
                    QFile report(output);
                    if (!image.save(screenshot) || !report.open(QFile::WriteOnly)) {
                        app.exit(2);
                        return;
                    }
                    const auto bytes = QJsonDocument(result).toJson();
                    if (report.write(bytes) != bytes.size()) {
                        app.exit(2);
                        return;
                    }
                    std::printf("P1 replay: %llu reps; %s\n",
                                static_cast<unsigned long long>(r.completedReps), qPrintable(output));
                    app.quit();
                });
            });
        }
        QString error;
        if (!w.startPoseReplay(parser.value("replay"), error)) {
            std::fprintf(stderr, "姿态回放失败：%s\n", qPrintable(error));
            return 2;
        }
    }
    if (parser.isSet("export-samples")) {
        QString output = parser.value("export-samples");
        if (!QDir().mkpath(output))
            return 2;
        bool csv = w.sessions()->exportSample(QDir(output).filePath("sample-angles.csv"), true);
        bool html = w.sessions()->exportSample(QDir(output).filePath("sample-report.html"), false);
        return csv && html ? 0 : 2;
    }
    if (parser.isSet("capture")) {
        QString output = parser.value("capture");
        QTimer::singleShot(80, &w, [&w, &app, output] {
            if (!QDir().mkpath(output)) {
                app.exit(2);
                return;
            }
            w.resize(1440, 900);
            w.centralWidget()->setFocus();
            for (int i = 0; i < 6; i++) {
                w.navigate(static_cast<ui::PageId>(i));
                QApplication::processEvents();
                QImage image(w.centralWidget()->size(), QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::transparent);
                w.centralWidget()->render(&image);
                QString path = QDir(output).filePath(QString("page-%1.png").arg(i + 1));
                if (!image.save(path)) {
                    app.exit(2);
                    return;
                }
                QJsonArray geometry;
                for (auto widget : w.centralWidget()->findChildren<QWidget *>()) {
                    if (!widget->isVisibleTo(w.centralWidget()) || widget->objectName().isEmpty())
                        continue;
                    auto point = widget->mapTo(w.centralWidget(), QPoint());
                    geometry.append(QJsonObject{{"class", widget->metaObject()->className()},
                                                {"name", widget->objectName()},
                                                {"x", point.x()},
                                                {"y", point.y()},
                                                {"w", widget->width()},
                                                {"h", widget->height()}});
                }
                QFile geo(QDir(output).filePath(QString("page-%1-layout.json").arg(i + 1)));
                if (geo.open(QFile::WriteOnly))
                    geo.write(QJsonDocument(geometry).toJson());
                std::printf("Captured %s\n", qPrintable(path));
            }
            app.quit();
        });
    }
    return app.exec();
}
