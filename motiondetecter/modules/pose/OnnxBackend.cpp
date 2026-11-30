#include "OnnxBackend.h"

#include "onnx/ort_shim.h"

#include "core/types.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QLibrary>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace pose {

namespace {

constexpr int kInputSize = 640;
constexpr int kAnchors = 8400;
constexpr int kChannels = 56;   // 4 box + 1 score + 17 * (x, y, conf)

struct CocoBlaze {
    int coco;
    int blaze;
};

// COCO-17 → BlazePose-33 槽位。未映射的槽位（手指、脚趾、嘴、内外眼角）保持 invalid。
const CocoBlaze kCocoToBlaze[17] = {
    {0, core::kpNose},          {1, core::kpLeftEye},       {2, core::kpRightEye},
    {3, core::kpLeftEar},       {4, core::kpRightEar},      {5, core::kpLeftShoulder},
    {6, core::kpRightShoulder}, {7, core::kpLeftElbow},     {8, core::kpRightElbow},
    {9, core::kpLeftWrist},     {10, core::kpRightWrist},   {11, core::kpLeftHip},
    {12, core::kpRightHip},     {13, core::kpLeftKnee},     {14, core::kpRightKnee},
    {15, core::kpLeftAnkle},    {16, core::kpRightAnkle},
};

inline float clampf01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

/// 读取 BGR 像素的双线性插值结果，写入 RGB。
inline void sampleBilinear(const core::Mat &m, float sx, float sy, float rgb[3])
{
    sx = std::clamp(sx, 0.0f, float(m.width() - 1));
    sy = std::clamp(sy, 0.0f, float(m.height() - 1));
    const int x0 = int(sx);
    const int y0 = int(sy);
    const int x1 = std::min(x0 + 1, m.width() - 1);
    const int y1 = std::min(y0 + 1, m.height() - 1);
    const float fx = sx - float(x0);
    const float fy = sy - float(y0);

    const uchar *r0 = m.data() + qsizetype(y0) * m.stride();
    const uchar *r1 = m.data() + qsizetype(y1) * m.stride();

    for (int c = 0; c < 3; ++c) {
        const int offset = 2 - c;   // BGR -> RGB
        const float v00 = r0[x0 * 3 + offset];
        const float v10 = r0[x1 * 3 + offset];
        const float v01 = r1[x0 * 3 + offset];
        const float v11 = r1[x1 * 3 + offset];
        const float top = v00 + (v10 - v00) * fx;
        const float bottom = v01 + (v11 - v01) * fx;
        rgb[c] = (top + (bottom - top) * fy) / 255.0f;
    }
}

/// letterbox 到 640×640，输出 NCHW float（RGB，0~1，空白填 114/255）。
void letterbox(const core::Mat &m, std::vector<float> &dst, float *scaleOut, float *padXOut,
               float *padYOut)
{
    dst.assign(size_t(3) * kInputSize * kInputSize, 114.0f / 255.0f);

    const int w = m.width();
    const int h = m.height();
    const float scale = std::min(float(kInputSize) / float(w), float(kInputSize) / float(h));
    const int nw = std::min(kInputSize, int(std::lround(float(w) * scale)));
    const int nh = std::min(kInputSize, int(std::lround(float(h) * scale)));
    const float padX = float(kInputSize - nw) * 0.5f;
    const float padY = float(kInputSize - nh) * 0.5f;

    for (int y = 0; y < nh; ++y) {
        for (int x = 0; x < nw; ++x) {
            const float sx = (float(x) + 0.5f) / scale - 0.5f;
            const float sy = (float(y) + 0.5f) / scale - 0.5f;
            float rgb[3];
            sampleBilinear(m, sx, sy, rgb);
            const int dx = int(padX) + x;
            const int dy = int(padY) + y;
            const size_t pixel = size_t(dy) * kInputSize + size_t(dx);
            for (int c = 0; c < 3; ++c) dst[size_t(c) * kInputSize * kInputSize + pixel] = rgb[c];
        }
    }

    *scaleOut = scale;
    *padXOut = padX;
    *padYOut = padY;
}

} // namespace

struct OnnxBackend::Impl {
    QLibrary lib;
    const OrtApi *api = nullptr;
    OrtEnv *env = nullptr;
    OrtSession *session = nullptr;
    OrtSessionOptions *opts = nullptr;
    OrtMemoryInfo *memInfo = nullptr;
    OrtAllocator *alloc = nullptr;
    std::string inputName;
    std::string outputName;
    std::vector<float> inputBuf;
};

OnnxBackend::OnnxBackend(QString modelPath)
    : m_impl(std::make_unique<Impl>()), m_modelPath(std::move(modelPath))
{
}

OnnxBackend::~OnnxBackend()
{
    unload();
}

QString OnnxBackend::defaultModelPath()
{
    // 显式开启：只有设置了 MOCAP_POSE_MODEL 才用真模型。
    // 这样默认（双击 exe）仍然走演示数据源，不会因为放了模型就把演示骨架弄没。
    const QByteArray env = qgetenv("MOCAP_POSE_MODEL");
    if (env.isEmpty()) return QString();
    if (env == "off" || env == "synthetic" || env == "0") return QString();
    return QString::fromLocal8Bit(env);
}

bool OnnxBackend::load(const core::PoseConfig &config, QString *error)
{
    unload();
    m_config = config;

    auto fail = [&](const QString &msg) {
        if (error) *error = msg;
        unload();
        return false;
    };

    if (m_modelPath.isEmpty() || !QFileInfo::exists(m_modelPath))
        return fail(QStringLiteral("模型文件不存在：%1").arg(m_modelPath));

    Impl &d = *m_impl;

    // 必须按绝对路径先找：系统里（Office / 厂商软件）可能自带一个老版本 onnxruntime.dll，
    // 直接 QLibrary("onnxruntime.dll") 会命中 System32 的 1.17，API 版本对不上。
#ifdef Q_OS_WIN
    const QString libraryName = QStringLiteral("onnxruntime.dll");
#elif defined(Q_OS_MACOS)
    const QString libraryName = QStringLiteral("libonnxruntime.dylib");
#else
    const QString libraryName = QStringLiteral("libonnxruntime.so");
#endif
    QStringList candidates;
    const auto configuredLibrary = qEnvironmentVariable("MOCAP_ORT_LIBRARY");
    if (!configuredLibrary.isEmpty()) candidates << configuredLibrary;
    else candidates << QCoreApplication::applicationDirPath() + '/' + libraryName
                    << QFileInfo(m_modelPath).absolutePath() + '/' + libraryName;
    for (const QString &candidate : candidates) {
        if (!QFileInfo::exists(candidate)) continue;
        d.lib.setFileName(candidate);
        if (d.lib.load()) break;
    }
    if (!d.lib.isLoaded()) {
        if (!configuredLibrary.isEmpty())
            return fail(QStringLiteral("无法加载指定的 ONNX Runtime：%1").arg(configuredLibrary));
        d.lib.setFileName(libraryName);
        if (!d.lib.load())
            return fail(QStringLiteral("无法加载 %1：%2").arg(libraryName, d.lib.errorString()));
    }

    auto getBase = reinterpret_cast<const OrtApiBase *(*)(void)>(
        reinterpret_cast<void *>(d.lib.resolve("OrtGetApiBase")));
    if (!getBase) return fail(QStringLiteral("%1 缺少 OrtGetApiBase").arg(libraryName));

    d.api = getBase()->GetApi(ORT_API_VERSION);
    if (!d.api) return fail(QStringLiteral("ORT GetApi(%1) 失败").arg(ORT_API_VERSION));

    const OrtApi *api = d.api;
    auto ok = [&](OrtStatus *st, const QString &what) {
        if (!st) return true;
        const QString msg = what + QStringLiteral("：")
                            + QString::fromUtf8(api->GetErrorMessage(st));
        api->ReleaseStatus(st);
        if (error) *error = msg;
        return false;
    };

    if (!ok(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "mocap-pose", &d.env), "CreateEnv"))
        return false;
    if (!ok(api->CreateSessionOptions(&d.opts), "CreateSessionOptions")) return false;

    const int threads = std::max(1, config.threads);
    if (!ok(api->SetIntraOpNumThreads(d.opts, threads), "SetIntraOpNumThreads")) return false;
    if (!ok(api->SetSessionGraphOptimizationLevel(d.opts, ORT_ENABLE_ALL), "GraphOptimization")) return false;

#ifdef Q_OS_WIN
    const auto nativePath = QDir::toNativeSeparators(m_modelPath).toStdWString();
#else
    const auto nativePath = QFile::encodeName(m_modelPath);
#endif
    if (!ok(api->CreateSession(d.env, nativePath.data(), d.opts, &d.session), "CreateSession"))
        return false;

    auto checkLayout = [&](bool input) {
        OrtTypeInfo *info = nullptr;
        const OrtTensorTypeAndShapeInfo *tensor = nullptr;
        auto status = input ? api->SessionGetInputTypeInfo(d.session,0,&info)
                            : api->SessionGetOutputTypeInfo(d.session,0,&info);
        bool matches = ok(status,"ModelTypeInfo");
        if (matches) matches = ok(api->CastTypeInfoToTensorInfo(info,&tensor),"TensorInfo") && tensor;
        size_t count = 0;
        ONNXTensorElementDataType type{};
        const std::vector<int64_t> expected = input ? std::vector<int64_t>{1,3,640,640}
                                                   : std::vector<int64_t>{1,56,8400};
        if (matches) matches = ok(api->GetDimensionsCount(tensor,&count),"Dimensions") && count==expected.size();
        if (matches) {
            std::vector<int64_t> dimensions(count);
            matches = ok(api->GetDimensions(tensor,dimensions.data(),count),"Shape") && dimensions==expected;
        }
        if (matches) matches = ok(api->GetTensorElementType(tensor,&type),"ElementType") &&
                               type==ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
        if (info) api->ReleaseTypeInfo(info);
        return matches;
    };
    if (!checkLayout(true) || !checkLayout(false))
        return fail(QStringLiteral("模型布局不匹配：需要 float32 输入 [1,3,640,640]，输出 [1,56,8400]（无内置 NMS）"));

    if (!ok(api->GetAllocatorWithDefaultOptions(&d.alloc), "GetAllocator")) return false;

    char *inName = nullptr;
    char *outName = nullptr;
    if (!ok(api->SessionGetInputName(d.session, 0, d.alloc, &inName), "SessionGetInputName"))
        return false;
    if (!ok(api->SessionGetOutputName(d.session, 0, d.alloc, &outName), "SessionGetOutputName"))
        return false;
    d.inputName = inName;
    d.outputName = outName;
    if (!ok(api->AllocatorFree(d.alloc, inName), "FreeInputName")) return false;
    if (!ok(api->AllocatorFree(d.alloc, outName), "FreeOutputName")) return false;

    if (!ok(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &d.memInfo),
            "CreateCpuMemoryInfo"))
        return false;

    m_ready = true;
    return true;
}

void OnnxBackend::unload()
{
    m_ready = false;
    if (!m_impl) return;
    Impl &d = *m_impl;
    const OrtApi *api = d.api;
    if (api) {
        if (d.session) api->ReleaseSession(d.session);
        if (d.memInfo) api->ReleaseMemoryInfo(d.memInfo);
        if (d.opts) api->ReleaseSessionOptions(d.opts);
        if (d.env) api->ReleaseEnv(d.env);
    }
    d.session = nullptr;
    d.memInfo = nullptr;
    d.opts = nullptr;
    d.env = nullptr;
    if (d.lib.isLoaded()) d.lib.unload();
    d.api = nullptr;
}

bool OnnxBackend::infer(const core::Mat &frame, qint64 timestampMs, QVector<core::Keypoint> *out)
{
    Q_UNUSED(timestampMs)
    if (!m_ready || !out || frame.empty()) return false;

    Impl &d = *m_impl;
    const OrtApi *api = d.api;

    float scale = 1.0f, padX = 0.0f, padY = 0.0f;
    letterbox(frame, d.inputBuf, &scale, &padX, &padY);

    const int64_t inputShape[4] = {1, 3, kInputSize, kInputSize};
    OrtValue *inputTensor = nullptr;
    OrtStatus *st = api->CreateTensorWithDataAsOrtValue(
        d.memInfo, d.inputBuf.data(), d.inputBuf.size() * sizeof(float), inputShape, 4,
        ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inputTensor);
    if (st) {
        api->ReleaseStatus(st);
        return false;
    }

    const char *inputNames[1] = {d.inputName.c_str()};
    const char *outputNames[1] = {d.outputName.c_str()};
    OrtValue *outputTensor = nullptr;
    st = api->Run(d.session, nullptr, inputNames, &inputTensor, 1, outputNames, 1, &outputTensor);
    api->ReleaseValue(inputTensor);
    if (st) {
        api->ReleaseStatus(st);
        return false;
    }

    // The decoder below requires exactly float32 [1,56,8400], without NMS.
    OrtTensorTypeAndShapeInfo *shape = nullptr;
    size_t dimensions = 0;
    int64_t sizes[3]{};
    ONNXTensorElementDataType elementType{};
    st = api->GetTensorTypeAndShape(outputTensor, &shape);
    bool layoutOk = !st;
    if (st) api->ReleaseStatus(st);
    if (layoutOk) {
        st = api->GetDimensionsCount(shape, &dimensions);
        layoutOk = !st && dimensions == 3;
        if (st) api->ReleaseStatus(st);
        if (layoutOk) {
            st = api->GetDimensions(shape, sizes, 3);
            layoutOk = !st && sizes[0] == 1 && sizes[1] == kChannels && sizes[2] == kAnchors;
            if (st) api->ReleaseStatus(st);
        }
        if (layoutOk) {
            st = api->GetTensorElementType(shape, &elementType);
            layoutOk = !st && elementType == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
            if (st) api->ReleaseStatus(st);
        }
    }
    if (shape) api->ReleaseTensorTypeAndShapeInfo(shape);
    if (!layoutOk) {
        api->ReleaseValue(outputTensor);
        return false;
    }

    float *data = nullptr;
    st = api->GetTensorMutableData(outputTensor, reinterpret_cast<void **>(&data));
    if (st) {
        api->ReleaseStatus(st);
        api->ReleaseValue(outputTensor);
        return false;
    }

    int best = -1;
    float bestScore = 0.0f;
    for (int i = 0; i < kAnchors; ++i) {
        const float s = data[4 * kAnchors + i];
        if (s > bestScore) {
            bestScore = s;
            best = i;
        }
    }

    bool ok = false;
    if (best >= 0 && bestScore >= 0.25f) {
        out->resize(core::kKeypointCount);
        for (auto &kp : *out) kp = core::Keypoint{};

        for (const auto &map : kCocoToBlaze) {
            const float x = data[(5 + 3 * map.coco) * kAnchors + best];
            const float y = data[(6 + 3 * map.coco) * kAnchors + best];
            const float c = data[(7 + 3 * map.coco) * kAnchors + best];

            core::Keypoint kp;
            kp.x = clampf01((x - padX) / scale / float(frame.width()));
            kp.y = clampf01((y - padY) / scale / float(frame.height()));
            kp.confidence = std::clamp(c, 0.0f, 1.0f);
            kp.valid = kp.confidence > 0.05f;
            (*out)[map.blaze] = kp;
        }
        ok = true;
    }

    api->ReleaseValue(outputTensor);
    return ok;
}

} // namespace pose
