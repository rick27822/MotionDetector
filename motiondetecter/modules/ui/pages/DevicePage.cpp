#include "DevicePage.h"
#include "modules/ui/theme/Theme.h"
#include "modules/ui/widgets/Controls.h"
#include <QGridLayout>
#include <QTabWidget>
#include <QTabBar>
#include "RealtimePage.h"
namespace ui {
DevicePage::DevicePage(AppState *s, DeviceController *c, RealtimePage *p1, QWidget *p)
    : QWidget(p), m_state(s), m_controller(c) {
    setObjectName("page");
    auto page = new QVBoxLayout(this);
    auto tabs = new QTabWidget;
    tabs->setObjectName("deviceTabs");
    tabs->tabBar()->setObjectName("deviceTabBar");
    page->addWidget(tabs);
    auto actual = new QWidget;
    actual->setObjectName("deviceTabPage");
    tabs->addTab(actual, "相机连接");
    auto live = new QHBoxLayout(actual);
    live->setContentsMargins(24,24,24,24);
    auto pairing = new CardWidget("手机配对", actual);
    auto qr = label("点击「连接手机」生成二维码", true);
    qr->setObjectName("liveDeviceQR");
    qr->setAlignment(Qt::AlignCenter);
    qr->setMinimumSize(265,265);
    pairing->body->addWidget(qr);
    pairing->body->addWidget(label("手机和电脑连接同一 Wi-Fi，用手机浏览器扫码。", true));
    pairing->body->addStretch();
    live->addWidget(pairing, 1);
    auto details = new CardWidget("采集设备", actual);
    auto deviceName = title("未连接");
    deviceName->setObjectName("liveDeviceName");
    auto status = label("选择电脑摄像头或手机开始采集", true);
    status->setObjectName("liveDeviceStatus");
    auto metrics = label("—", true);
    metrics->setObjectName("liveDeviceMetrics");
    details->body->addWidget(deviceName);
    details->body->addWidget(status);
    details->body->addWidget(row("实际画面 / 采集帧率",metrics));
    auto pcButton = button("连接电脑摄像头", "liveConnectPC");
    auto cameras = new QComboBox;
    auto refreshDevices = button("刷新摄像头列表", "refreshCaptureDevices");
    const auto refreshCameraList = [=] {
        const auto selected = cameras->currentData();
        cameras->clear();
        for (const auto &info : p1->camera->discoverDevices()) {
            if (info.protocol == "USB")
                cameras->addItem(info.name, info.id.section(':',1).toInt());
        }
        const int previous = cameras->findData(selected);
        if (previous >= 0) cameras->setCurrentIndex(previous);
        cameras->setPlaceholderText("未发现本机摄像头");
        pcButton->setEnabled(cameras->count() && (!s->realtimeInput || p1->cameraSelected()));
    };
    connect(refreshDevices,&QPushButton::clicked,this,refreshCameraList);
    refreshCameraList();
    details->body->addWidget(cameras);
    details->body->addWidget(refreshDevices);
    auto phoneButton = button("连接手机", "liveConnectPhone");
    auto updateNetworkLabel = [=] { phoneButton->setText(s->config.networkProtocol=="RTSP" ? "连接 RTSP 摄像头" : "连接手机"); };
    updateNetworkLabel();
    connect(s,&AppState::configChanged,this,updateNetworkLabel);
    auto end = button("断开连接", "liveDisconnectDevice");
    end->setEnabled(false);
    details->body->addWidget(pcButton);
    details->body->addWidget(phoneButton);
    details->body->addWidget(end);
    details->body->addStretch();
    live->addWidget(details, 1);
    connect(pcButton, &QPushButton::clicked, p1, [=] { p1->connectCamera(false,cameras->currentData().toInt()); });
    connect(phoneButton, &QPushButton::clicked, p1, [p1] { p1->connectCamera(true); });
    connect(end, &QPushButton::clicked, p1, &RealtimePage::disconnectCamera);
    connect(p1, &RealtimePage::captureSourceChanged, this, [=](const QString &name) {
        deviceName->setText(name.isEmpty() ? "未连接" : name);
        qr->setText("点击「连接手机」生成二维码");
        metrics->setText("—");
        status->setText(name.isEmpty() ? "已断开" : "正在连接");
        end->setEnabled(!name.isEmpty());
    });
    connect(p1->camera, &CameraStream::pairingReady, this, [=](const QImage &img) {
        qr->setPixmap(QPixmap::fromImage(img).scaled(260,260,Qt::KeepAspectRatio,Qt::FastTransformation));
        status->setText("等待手机扫码");
    });
    connect(p1->camera, &CameraStream::statusChanged, this, [=](const QString &text) {
        status->setText(text);
        metrics->setText("—");
    });
    connect(p1->camera, &CameraStream::captureMeasured, this, [=](QSize size, double fps, const QString &) {
        status->setText("已连接");
        QString rate = fps > 0 ? QString::number(fps,'f',1) + " fps" : QString("测量中");
        QString values = QString("%1 × %2 / %3").arg(size.width()).arg(size.height()).arg(rate);
        const auto info = p1->camera->deviceInfo();
        if (info.protocol == "WebRTC") {
            values += info.rttMs >= 0 ? QString(" · 网络往返 %1 ms").arg(qRound(info.rttMs)) : " · 往返时间未知";
            values += info.battery >= 0 ? QString(" · 电量 %1%").arg(info.battery) : " · 电量未知";
        }
        metrics->setText(values);
    });
    connect(s, &AppState::deviceChanged, this, [=] {
        pcButton->setEnabled(cameras->count() && (!s->realtimeInput || p1->cameraSelected()));
        phoneButton->setEnabled(!s->realtimeInput || p1->cameraSelected());
    });
    auto samples = new QWidget;
    samples->setObjectName("deviceTabPage");
    tabs->addTab(samples, "样例设备");
    auto root = new QHBoxLayout(samples);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(24);
    auto pair = new CardWidget({}, this, 24);
    pair->setFixedWidth(400);
    pair->body->setSpacing(16);
    auto heading = title("扫码连接手机摄像头");
    heading->setAlignment(Qt::AlignCenter);
    pair->body->addWidget(heading);
    pair->body->addWidget(new PairingPlaceholder, 0, Qt::AlignHCenter);
    auto intro = label(
        "这里展示样例设备。连接真实相机请切换到「相机连接」。", true);
    intro->setWordWrap(true);
    intro->setStyleSheet("color:#A1A1AA;font-size:12px;");
    pair->body->addWidget(intro);
    for (int i = 0; i < 3; i++) {
        QStringList steps = {"手机与电脑连接同一 Wi-Fi 网络", "扫描真实配对码并允许摄像头权限",
                             "推流成功后即可开始实时检测"};
        pair->body->addWidget(
            label(QString("<font color='#FF8800'>%1</font>　%2").arg(i + 1).arg(steps[i])));
    }
    pair->body->addStretch();
    root->addWidget(pair);
    auto right = new QVBoxLayout;
    right->setSpacing(20);
    auto devices = new CardWidget("已发现设备", this);
    devices->setFixedHeight(267);
    devices->body->setSpacing(10);
    auto device = [&](const QString &name, const QString &detail, QPushButton *&action,
                      const QString &id) {
        auto card = new CardWidget({}, devices, 12);
        card->setObjectName("subcard");
        card->setFixedHeight(58);
        auto h = new QHBoxLayout;
        auto v = new QVBoxLayout;
        v->setSpacing(2);
        v->addWidget(label(name));
        auto d = label(detail, true);
        d->setStyleSheet("font-size:11px;color:#A1A1AA;font-family:'Menlo';");
        v->addWidget(d);
        h->addLayout(v);
        h->addStretch();
        action = button("连接", id);
        action->setStyleSheet("padding:3px 10px;font-size:12px;color:#FF8800;");
        h->addWidget(action);
        card->body->addLayout(h);
        devices->body->addWidget(card);
    };
    device("iPhone 15 Pro", "192.168.1.24 · 样例设备", m_iphone, "connectIphone");
    device("Xiaomi 14 Ultra", "192.168.1.31 · 在线样例", m_xiaomi, "connectXiaomi");
    QPushButton *offline;
    device("iPad Pro", "离线 · 2 小时前（样例）", offline, "connectOffline");
    offline->setText("不可用");
    offline->setEnabled(false);
    right->addWidget(devices);
    auto info = new CardWidget({}, this);
    info->setFixedHeight(257);
    m_info = title("");
    info->body->addWidget(m_info);
    auto grid = new QGridLayout;
    grid->setSpacing(12);
    QStringList labels = {"分辨率", "帧率", "网络延迟（样例）", "电量（样例）"};
    QStringList values = {"1920×1080", "30 fps", "45 ms", "78%"};
    for (int i = 0; i < 4; i++) {
        auto box = new CardWidget({}, info, 12);
        box->setObjectName("subcard");
        box->setFixedHeight(61);
        box->body->setSpacing(4);
        box->body->addWidget(label(labels[i], true));
        auto val = title(values[i]);
        m_infoValues.append(val);
        if (i == 3)
            val->setStyleSheet("color:#00E676;font-size:14px;font-family:'Menlo';");
        box->body->addWidget(val);
        grid->addWidget(box, i / 2, i % 2);
    }
    info->body->addLayout(grid);
    auto actions = new QHBoxLayout;
    m_disconnect = button("断开连接", "disconnectDevice", "danger");
    m_refresh = button("刷新设备", "refreshDevices");
    actions->addWidget(m_disconnect);
    actions->addWidget(m_refresh);
    info->body->addLayout(actions);
    right->addWidget(info);
    m_status = label("设备与地址均为 UI 样例，未建立真实网络连接。", true);
    m_status->setWordWrap(true);
    right->addWidget(m_status);
    right->addStretch();
    root->addLayout(right, 1);
    connect(m_iphone, &QPushButton::clicked, c, [c] { c->connectDevice("iphone"); });
    connect(m_xiaomi, &QPushButton::clicked, c, [c] { c->connectDevice("xiaomi"); });
    connect(m_disconnect, &QPushButton::clicked, c, &DeviceController::disconnectDevice);
    connect(m_refresh, &QPushButton::clicked, c, &DeviceController::refresh);
    connect(s, &AppState::deviceChanged, this, &DevicePage::refresh);
    connect(s, &AppState::configChanged, this, &DevicePage::refresh);
    connect(c, &DeviceController::busyChanged, this, [this] { refresh(); });
    connect(c, &DeviceController::feedback, this, [this](const QString &m, bool ok) {
        m_status->setText(m);
        m_status->setStyleSheet(ok ? "color:#A1A1AA;" : "color:#FF6B80;");
    });
    refresh();
}
void DevicePage::refresh() {
    QStringList values = {m_state->config.resolution, QString::number(m_state->config.fps) + " fps",
                          "45 ms", "78%"};
    for (int i = 0; i < m_infoValues.size(); i++)
        m_infoValues[i]->setText(m_state->connected && !m_state->realtimeInput ? values[i] : "—");
    bool busy = m_controller->busy();
    m_info->setText("设备信息 · " + (m_state->connected ? m_state->deviceName : "未连接"));
    m_iphone->setText(m_state->connected && m_state->deviceId == "iphone" ? "使用中" : "连接");
    m_xiaomi->setText(m_state->connected && m_state->deviceId == "xiaomi" ? "使用中" : "连接");
    m_iphone->setEnabled(!m_state->realtimeInput && !busy && (!m_state->connected || m_state->deviceId != "iphone"));
    m_xiaomi->setEnabled(!m_state->realtimeInput && !busy && (!m_state->connected || m_state->deviceId != "xiaomi"));
    m_disconnect->setEnabled(m_state->connected && !busy);
    m_refresh->setEnabled(!busy && !m_state->realtimeInput);
    if (m_state->realtimeInput)
        m_status->setText("当前姿态或相机输入由主程序管理；此页签仅展示样例设备。");
    m_refresh->setText(busy ? "正在处理…" : "刷新设备");
}
} // namespace ui
