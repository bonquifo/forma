#include "JobManager.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QThread>
#include <QThreadPool>
#include <QTimerEvent>

namespace forma {

JobManager::JobManager(QObject* parent) : QObject(parent) {}

JobManager::~JobManager() {
    cancelAll();
    waitForAll(10000);
}

int JobManager::start(const QString& name, uint64_t revision, Work work, Done done) {
    int id = m_next++;
    auto ctx = std::make_shared<JobContext>();
    m_jobs[id] = {name, ctx};
    if (!m_timer) m_timer = startTimer(100);
    emit changed();
    QPointer<JobManager> self(this);
    QThreadPool::globalInstance()->start([self, id, name, revision, ctx, work = std::move(work), done = std::move(done)]() mutable {
        JobResult r;
        r.id = id;
        r.name = name;
        r.revision = revision;
        QElapsedTimer t;
        t.start();
        try {
            r.value = work(*ctx);
        } catch (const std::bad_alloc&) {
            r.failed = true;
            r.error = QStringLiteral("Out of memory while running \u201c%1\u201d; the document is unchanged").arg(name);
        } catch (const std::exception& e) {
            r.failed = true;
            r.error = QString::fromUtf8(e.what());
        } catch (...) {
            r.failed = true;
            r.error = QStringLiteral("Unknown failure in background job");
        }
        r.cancelled = ctx->cancelled();
        r.seconds = t.elapsed() / 1000.0;
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, r, done]() {
            if (!self) return;
            self->m_jobs.erase(r.id);
            if (self->m_jobs.empty() && self->m_timer) { self->killTimer(self->m_timer); self->m_timer = 0; }
            if (done) done(r);
            emit self->finished(r.id, !r.failed && !r.cancelled, r.error);
            emit self->changed();
            emit self->progressChanged();
        }, Qt::QueuedConnection);
    });
    return id;
}

void JobManager::cancel(int id) {
    auto it = m_jobs.find(id);
    if (it != m_jobs.end()) it->second.ctx->cancel = true;
}

void JobManager::cancelAll() {
    for (auto& [id, e] : m_jobs) e.ctx->cancel = true;
}

void JobManager::waitForAll(int timeoutMs) {
    QElapsedTimer t;
    t.start();
    while (!m_jobs.empty() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
}

QString JobManager::activeName() const { return m_jobs.empty() ? QString() : m_jobs.begin()->second.name; }

double JobManager::progress() const {
    if (m_jobs.empty()) return 0;
    double p = 0;
    for (auto& [id, e] : m_jobs) p += e.ctx->progress.load();
    return p / m_jobs.size();
}

void JobManager::timerEvent(QTimerEvent*) { emit progressChanged(); }

} // namespace forma
