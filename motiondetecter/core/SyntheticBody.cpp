#include "SyntheticBody.h"

#include <QtMath>
#include <algorithm>
#include <cmath>

namespace core {
namespace demo {

namespace {

constexpr float kDStand = 0.309f;   // 髋-踝距离（站直）
constexpr float kDDeep = 0.200f;    // 髋-踝距离（蹲底）

float smoothstep(float t)
{
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float noise01(qint64 tMs, int seed)
{
    const double v = std::sin(double(tMs) * 0.0031 + double(seed) * 1.7) * 0.5 + 0.5;
    return float(v);
}

/// 每隔 8s 让 1 个关键点置信度跌落到阈值以下，用于演示「低置信度插值补全」。
float dropoutFactor(qint64 tMs, int index)
{
    const qint64 window = 8000;
    const double phase = double(tMs % window) / double(window);
    const int slot = int((tMs / window) % 3);
    const int victim = (slot == 0) ? kpLeftWrist : (slot == 1 ? kpRightAnkle : kpLeftKnee);
    if (index != victim) return 1.0f;
    if (phase < 0.62 || phase > 0.68) return 1.0f;
    return 0.32f;
}

float baseConfidence(int index)
{
    if (index <= 10) return 0.95f;                 // 头部
    if (index <= 16) return 0.94f;                 // 肩臂
    if (index <= 22) return 0.74f;                 // 手部
    if (index >= kpLeftAnkle) return 0.88f;        // 踝/脚
    return 0.93f;                                  // 髋膝
}

void put(QVector<Keypoint> &kps, int index, float x, float y, float conf)
{
    Keypoint k;
    k.x = x;
    k.y = y;
    k.confidence = clampf(conf, 0.0f, 1.0f);
    k.valid = k.confidence > 0.2f;
    kps[index] = k;
}

} // namespace

float SyntheticBody::squatPhase(qint64 tMs)
{
    const qint64 p = ((tMs % kPeriodMs) + kPeriodMs) % kPeriodMs;
    const float t = float(p) / float(kPeriodMs);
    // 0.00-0.34 下蹲 | 0.34-0.46 蹲底停顿 | 0.46-0.80 起身 | 0.80-1.00 站立
    if (t < 0.34f) return smoothstep(t / 0.34f);
    if (t < 0.46f) return 1.0f;
    if (t < 0.80f) return 1.0f - smoothstep((t - 0.46f) / 0.34f);
    return 0.0f;
}

void SyntheticBody::fillKeypoints(QVector<Keypoint> &out, qint64 tMs, float centerX, float ankleY)
{
    if (out.size() != kKeypointCount) out.resize(kKeypointCount);

    const float s = squatPhase(tMs);
    const float d = kDStand - (kDStand - kDDeep) * s;
    const float half = d * 0.5f;
    const float h = std::sqrt(std::max(0.0f, kThigh * kThigh - half * half));

    const float sway = 0.0035f * std::sin(float(tMs) * 0.0011f);
    const float breath = 0.003f * std::sin(float(tMs) * 0.0016f);
    const float lean = 0.052f * s + sway;

    const float hipY = ankleY - d;
    const float hipX = centerX - 0.020f + sway * 0.4f;
    const float ankleX = centerX + 0.018f;
    const float shoulderX = hipX + lean;
    const float shoulderY = hipY - kTorso + breath;
    const float kneeX = hipX + h;
    const float kneeY = ankleY - half;

    // ---------------- 头部（侧脸） ----------------
    const float headX = shoulderX + 0.014f + 0.020f * s;
    const float headY = shoulderY - 0.092f;
    put(out, kpNose, headX + 0.037f, headY + 0.008f, 0.96f);
    put(out, kpLeftEyeInner, headX + 0.014f, headY - 0.012f, 0.93f);
    put(out, kpLeftEye, headX + 0.020f, headY - 0.012f, 0.93f);
    put(out, kpLeftEyeOuter, headX + 0.027f, headY - 0.011f, 0.91f);
    put(out, kpRightEyeInner, headX + 0.012f, headY - 0.010f, 0.92f);
    put(out, kpRightEye, headX + 0.018f, headY - 0.010f, 0.92f);
    put(out, kpRightEyeOuter, headX + 0.025f, headY - 0.009f, 0.90f);
    put(out, kpLeftEar, headX - 0.022f, headY - 0.002f, 0.90f);
    put(out, kpRightEar, headX - 0.026f, headY + 0.001f, 0.89f);
    put(out, kpMouthLeft, headX + 0.021f, headY + 0.030f, 0.88f);
    put(out, kpRightMouth, headX + 0.027f, headY + 0.031f, 0.88f);

    // ---------------- 四肢（近侧 = 左，远侧 = 右）----------------
    for (int side = -1; side <= 1; side += 2) {
        const bool left = (side > 0);
        const float legScale = left ? 1.0f : 0.94f;   // 远侧腿略浅，制造左右差异
        const float hipPx = hipX + side * 0.010f;
        const float kneePx = hipX + side * 0.008f + h * legScale;
        const float anklePx = ankleX + side * 0.012f;

        put(out, left ? kpLeftHip : kpRightHip, hipPx, hipY, 0.95f);
        put(out, left ? kpLeftKnee : kpRightKnee, kneePx, kneeY + (left ? 0.0f : 0.006f), 0.93f);
        put(out, left ? kpLeftAnkle : kpRightAnkle, anklePx, ankleY, 0.88f);
        put(out, left ? kpLeftHeel : kpRightHeel, anklePx - 0.030f, ankleY + 0.016f, 0.84f);
        put(out, left ? kpLeftFootIndex : kpRightFootIndex, anklePx + 0.050f, ankleY + 0.018f, 0.82f);

        const float shoulderPx = shoulderX + side * 0.013f;
        put(out, left ? kpLeftShoulder : kpRightShoulder, shoulderPx, shoulderY, 0.96f);

        // 屈肘、双手前伸（抱重物深蹲）
        const float elbowX = shoulderX + side * 0.009f + 0.046f;
        const float elbowY = shoulderY + 0.106f;
        const float wristX = shoulderX + side * 0.007f + 0.098f;
        const float wristY = shoulderY + 0.040f;
        put(out, left ? kpLeftElbow : kpRightElbow, elbowX, elbowY, 0.92f);
        put(out, left ? kpLeftWrist : kpRightWrist, wristX, wristY, 0.90f);
        put(out, left ? kpLeftPinky : kpRightPinky, wristX + 0.010f, wristY + 0.014f, 0.70f);
        put(out, left ? kpLeftIndex : kpRightIndex, wristX + 0.012f, wristY + 0.004f, 0.72f);
        put(out, left ? kpLeftThumb : kpRightThumb, wristX + 0.004f, wristY - 0.006f, 0.68f);
    }

    // ---------------- 置信度扰动 + 偶发丢点 ----------------
    // 归一化坐标的 x 量纲是画面宽度、y 是高度；本演示固定按 1280×720 渲染，
    // 因此把横向偏移按 H/W 压缩，保证「渲染出来的夹角」= 像素空间夹角。
    constexpr float kAspectFix = 720.0f / 1280.0f;
    for (auto &kp : out) kp.x = centerX + (kp.x - centerX) * kAspectFix;

    for (int i = 0; i < kKeypointCount; ++i) {
        float conf = baseConfidence(i) - 0.03f * noise01(tMs, i);
        conf *= dropoutFactor(tMs, i);
        out[i].confidence = clampf(conf, 0.0f, 1.0f);
        out[i].valid = out[i].confidence > 0.2f;
    }
}

float SyntheticBody::referenceKneeAngle(qint64 tMs)
{
    QVector<Keypoint> kps(kKeypointCount);
    fillKeypoints(kps, tMs);

    // 与 JointAngleCalculator 相同口径：x 先还原到像素等比空间再求角
    constexpr float kAspect = 1280.0f / 720.0f;
    auto eq = [](const Keypoint &k) {
        Keypoint r = k;
        r.x *= kAspect;
        return r;
    };
    return angleBetween(eq(kps[kpLeftHip]), eq(kps[kpLeftKnee]), eq(kps[kpLeftAnkle]));
}

} // namespace demo
} // namespace core
