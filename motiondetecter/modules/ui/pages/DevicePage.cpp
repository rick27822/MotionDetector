#include "DevicePage.h"

#include "RealtimePage.h"
#include "modules/ui/theme/Theme.h"
#include "modules/ui/widgets/Controls.h"
#include <QComboBox>
#include <QHBoxLayout>
#include <QPixmap>

namespace ui {

DevicePage::DevicePage(AppState *s, DeviceController *controller, RealtimePage *page, QWidget *p)
    : QWidget(p), m_state(s) {
    setObjectName("page");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(14);

    auto columns = new QHBoxLayout;
    columns->setSpacing(14);
    auto pairing = new CardWidget("手机配对", this);
    pairing->setMinimumWidth(340);
    auto qr = label("点击“连接手机”生成二维码", true);
    qr->setObjectName("liveDeviceQR");
    qr->setAlignment(Qt::AlignCenter);
    qr->setFixedSize(272, 272);
    qr->setStyleSheet("background:#13161A;border:1px solid #303640;border-radius:10px;");
    pairing->body->addWidget(qr, 0, Qt::AlignHCenter);
    auto qrHint = label("手机和电脑连接同一 Wi-Fi，用手机浏览器扫码。", true);
    qrHint->setWordWrap(true);
    pairing->body->addWidget(qrHint);

    auto details = new CardWidget("采集设备", this);
    auto deviceName = title("未连接");
    deviceName->setObjectName("liveDeviceName");
    auto status = label("选择摄像头后开始采集", true);
    status->setObjectName("liveDeviceStatus");
    status->setWordWrap(true);
    auto metrics = label("—", true);
    metrics->setObjectName("liveDeviceMetrics");
    details->body->addWidget(deviceName);
    details->body->addWidget(status);
    details->body->addWidget(row("实时画面 / 采集帧率", metrics));

    auto cameras = new QComboBox;
    cameras->setObjectName("cameraDeviceList");
    cameras->setAccessibleName("本机摄像头");
    auto refreshDevices = button("刷新列表", "refreshCaptureDevices");
    const auto refreshCameraList = [=] {
        const auto selected = cameras->currentData();
        cameras->clear();
        for (const auto &info : page->camera->discoverDevices())
            if (info.protocol == "USB") cameras->addItem(info.name, info.id.section(':', 1).toInt());
        const int previous = cameras->findData(selected);
        if (previous >= 0) cameras->setCurrentIndex(previous);
        cameras->setPlaceholderText("未发现本机摄像头");
    };
    connect(refreshDevices, &QPushButton::clicked, this, refreshCameraList);
    refreshCameraList();
    auto cameraPicker = new QHBoxLayout;
    cameraPicker->addWidget(cameras, 1);
    cameraPicker->addWidget(refreshDevices);
    details->body->addLayout(cameraPicker);

    auto pcButton = button("连接电脑摄像头", "liveConnectPC", "primary");
    auto phoneButton = button("连接手机", "liveConnectPhone");
    auto updateNetworkLabel = [=] {
        phoneButton->setText(s->config.networkProtocol == "RTSP" ? "连接 RTSP 摄像头" : "连接手机");
    };
    updateNetworkLabel();
    connect(s, &AppState::configChanged, this, updateNetworkLabel);
    auto disconnect = button("断开连接", "liveDisconnectDevice", "danger");
    disconnect->setEnabled(false);
    details->body->addWidget(pcButton);
    pairing->body->addWidget(phoneButton);
    pairing->body->addStretch();
    details->body->addWidget(disconnect);
    details->body->addStretch();
    columns->addWidget(details, 1);
    columns->addWidget(pairing, 1);
    root->addLayout(columns);
    root->addStretch();

    m_status = label("连接会开始采集。如需录像，请先在实时检测页选择“录制本次”。", true);
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    connect(pcButton, &QPushButton::clicked, page, [=] {
        page->connectCamera(false, cameras->currentData().toInt());
    });
    connect(phoneButton, &QPushButton::clicked, page, [page] { page->connectCamera(true); });
    connect(disconnect, &QPushButton::clicked, page, &RealtimePage::disconnectCamera);
    connect(page, &RealtimePage::captureSourceChanged, this, [=](const QString &name) {
        deviceName->setText(name.isEmpty() ? "未连接" : name);
        qr->setText("点击“连接手机”生成二维码");
        metrics->setText("—");
        status->setText(name.isEmpty() ? "已断开" : "正在连接");
        disconnect->setEnabled(!name.isEmpty());
    });
    connect(page->camera, &CameraStream::pairingReady, this, [=](const QImage &image) {
        qr->setPixmap(QPixmap::fromImage(image).scaled(260, 260, Qt::KeepAspectRatio,
                                                         Qt::FastTransformation));
        status->setText("等待手机扫码");
    });
    connect(page->camera, &CameraStream::statusChanged, this, [=](const QString &text) {
        status->setText(text);
        metrics->setText("—");
    });
    connect(page->camera, &CameraStream::captureMeasured, this,
            [=](QSize size, double fps, const QString &) {
                status->setText("已连接");
                QString values = QString("%1 × %2 / %3 fps")
                                     .arg(size.width())
                                     .arg(size.height())
                                     .arg(fps, 0, 'f', 1);
                const auto info = page->camera->deviceInfo();
                if (info.protocol == "WebRTC") {
                    if (info.rttMs >= 0) values += QString(" · %1 ms").arg(qRound(info.rttMs));
                    if (info.battery >= 0) values += QString(" · 电量 %1%").arg(info.battery);
                }
                metrics->setText(values);
            });
    connect(controller, &DeviceController::feedback, this,
            [this](const QString &message, bool success) {
                m_status->setText(message);
                m_status->setStyleSheet(success ? "color:#A1A1AA;" : "color:#FF6B80;");
            });
    connect(s, &AppState::cameraChanged, this, [=] {
        if (!s->cameraName.isEmpty()) deviceName->setText(s->cameraName);
    });
}

} // namespace ui
