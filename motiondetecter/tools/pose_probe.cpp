#include "modules/pose/PoseResources.h"
#include "modules/pose/PoseWorker.h"
#include "modules/pose/SkeletonPainter.h"
#include "../../modules/analysis/FullPoseAdapter.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QPainter>
#include <QSysInfo>
#include <algorithm>
#include <cstdio>
static QString hash(const QString &path) {
    QFile f(path); if (!f.open(QFile::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256); h.addData(&f); return QString::fromLatin1(h.result().toHex());
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCommandLineParser parser; parser.addHelpOption();
    parser.addOption({"image", "真实图片", "path"}); parser.addOption({"out", "验证输出目录", "directory"});
    parser.addOption({"model", "模型路径，默认自动发现", "path"});
    parser.addOption({"runtime", "运行库路径，默认自动发现", "path"});
    parser.addOption({"threads", "CPU线程数", "number", "4"});
    parser.process(app);
    const auto model=pose::modelResourcePath(parser.value("model"));
    const auto library=pose::runtimeResourcePath(parser.value("runtime"),model);
    QImage image(parser.value("image"));
    const auto directory=parser.value("out");
    if (image.isNull() || directory.isEmpty() || !QDir().mkpath(directory)) {
        std::fprintf(stderr,"无法读取图片或输出目录无效\n"); return 2;
    }
    pose::PoseWorker worker;
    auto config=core::PoseConfig::defaults(); config.useGpu=false; config.threads=parser.value("threads").toInt();
    if (config.threads<1 || config.threads>16) return 2;
    config.smoothingAlpha=1; config.interpolateMissing=false; config.confidenceThreshold=.5f;
    config.keypointMask=0x1ffffffffull; config.enableNose=true;
    QString error;
    if (!worker.configureBackend(config,model,false,error,library)) {
        std::fprintf(stderr,"真实后端加载失败：%s\n",qPrintable(error)); return 2;
    }
    const auto frame=std::make_shared<const core::Mat>(core::Mat::fromImage(image));
    core::PoseResult result;
    QJsonArray times;
    for (int i=0;i<13;++i) {
        worker.resetTracking(); QElapsedTimer clock; clock.start();
        result=worker.estimateFrame(frame,i*200);
        const double ms=clock.nsecsElapsed()/1e6;
        if (i>=3) times.append(ms);
    }
    const auto backend=worker.backendName();
    result.modelName=backend;
    auto document=motion::archiveFullPose<core::JointAngle>(result,"public-image-check");
    QImage annotated=image.convertToFormat(QImage::Format_RGB32);
    QPainter painter(&annotated);
    pose::SkeletonStyle style; style.glow=false;
    pose::SkeletonPainter::draw(painter,QRectF(QPointF(),image.size()),result,style,image.size());
    painter.end();
    auto blank=std::make_shared<const core::Mat>(image.width(),image.height());
    const auto noPerson=worker.estimateFrame(blank,3000);
    int valid=0; for (const auto &point:result.keypoints) if (point.valid) ++valid;
    double total=0; for (const auto &v:times) total+=v.toDouble();
    QJsonObject report{{"backend",backend},{"model",model},{"modelSha256",hash(model)},
        {"runtime",library},{"runtimeSha256",hash(library)},{"image",parser.value("image")},
        {"imageSha256",hash(parser.value("image"))},{"architecture",QSysInfo::currentCpuArchitecture()},
        {"imageWidth",image.width()},{"imageHeight",image.height()},{"pose",document},
        {"validKeypoints",valid},{"blankDetected",noPerson.detected},{"warmRunsMs",times},
        {"meanMs",total/times.size()},{"threads",config.threads},{"liveCameraVerified",false}};
    QFile output(QDir(directory).filePath("pose.json"));
    if (!output.open(QFile::WriteOnly) || output.write(QJsonDocument(report).toJson())<0 ||
        !annotated.save(QDir(directory).filePath("overlay.png"))) return 2;
    std::printf("backend=%s; detected=%d; valid keypoints=%d; blank detected=%d; mean=%.2f ms\n",
        qPrintable(backend),result.detected,valid,noPerson.detected,total/times.size());
    return result.detected && valid>=10 && !noPerson.detected ? 0:3;
}
