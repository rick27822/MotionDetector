#include "PoseEngine.h"

#include "PoseWorker.h"

#include <QMetaObject>

namespace pose {

PoseEngine::PoseEngine(QObject *parent) : IPoseEstimator(parent) {}

PoseEngine::~PoseEngine()
{
    if (m_thread) {
        m_thread->quit();
        m_thread->wait(3000);
        delete m_worker;
        m_worker = nullptr;
        delete m_thread;
        m_thread = nullptr;
    }
}

void PoseEngine::ensureWorker()
{
    if (m_worker) return;
    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("PoseThread"));
    m_worker = new PoseWorker;
    m_worker->moveToThread(m_thread);

    connect(m_worker, &PoseWorker::poseReady, this, &IPoseEstimator::poseReady);
    connect(m_worker, &PoseWorker::statsUpdated, this, [this](const core::PoseStats &s) {
        m_stats = s;
        emit statsUpdated(s);
    });
    connect(m_worker, &PoseWorker::backendSelected, this,
            [this](const QString &name, const QString &error) {
                m_backendName = name;
                if (!error.isEmpty()) emit errorOccurred(error);
            });
    m_thread->start();
    QMetaObject::invokeMethod(m_worker, "initialize", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_worker, "setConfig", Qt::QueuedConnection,
                              Q_ARG(core::PoseConfig, m_config));
}

bool PoseEngine::loadModel(const core::PoseConfig &config)
{
    m_config = config;
    ensureWorker();
    QMetaObject::invokeMethod(m_worker, "setConfig", Qt::QueuedConnection,
                              Q_ARG(core::PoseConfig, config));
    m_loaded = true;
    emit modelStateChanged(true, core::poseModelLabel(config.model));
    return true;
}

void PoseEngine::unloadModel()
{
    if (!m_loaded) return;
    m_loaded = false;
    emit modelStateChanged(false, QString());
}

void PoseEngine::applyConfig(const core::PoseConfig &config)
{
    const bool modelChanged = config.model != m_config.model;
    m_config = config;
    if (m_worker)
        QMetaObject::invokeMethod(m_worker, "setConfig", Qt::QueuedConnection,
                                  Q_ARG(core::PoseConfig, config));
    if (modelChanged && m_loaded) emit modelStateChanged(true, core::poseModelLabel(config.model));
}

void PoseEngine::submitFrame(core::MatPtr frame, qint64 timestampMs)
{
    if (!m_loaded || !m_worker) return;
    QMetaObject::invokeMethod(m_worker, "submit", Qt::QueuedConnection,
                              Q_ARG(core::MatPtr, frame), Q_ARG(qint64, timestampMs));
}

} // namespace pose
