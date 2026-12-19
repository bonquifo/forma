// Background jobs with cancellation, progress and document-revision checks.
// Results are delivered on the GUI thread; callers compare the revision the job
// started from with the live document and never apply stale results silently.
#pragma once
#include <QObject>
#include <QString>
#include <QVariant>
#include <atomic>
#include <functional>
#include <map>
#include <memory>

namespace forma {

struct JobContext {
    std::atomic<bool> cancel{false};
    std::atomic<double> progress{0.0};
    QString status;
    bool cancelled() const { return cancel.load(); }
};

struct JobResult {
    int id = 0;
    QString name;
    uint64_t revision = 0;   // document revision when the job started
    bool cancelled = false;
    bool failed = false;
    QString error;
    QVariant value;
    double seconds = 0;
};

class JobManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString activeName READ activeName NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    explicit JobManager(QObject* parent = nullptr);
    ~JobManager() override;

    using Work = std::function<QVariant(JobContext&)>;
    using Done = std::function<void(const JobResult&)>;
    /// Run `work` on the thread pool; `done` is invoked on this object's thread.
    int start(const QString& name, uint64_t revision, Work work, Done done);
    Q_INVOKABLE void cancel(int id);
    Q_INVOKABLE void cancelAll();
    /// Block until all jobs finish (tests, shutdown).
    void waitForAll(int timeoutMs = 30000);

    bool busy() const { return !m_jobs.empty(); }
    QString activeName() const;
    double progress() const;
    int count() const { return int(m_jobs.size()); }

signals:
    void changed();
    void progressChanged();
    void finished(int id, bool ok, const QString& message);

private:
    struct Entry { QString name; std::shared_ptr<JobContext> ctx; };
    std::map<int, Entry> m_jobs;
    int m_next = 1;
    int m_timer = 0;
    void timerEvent(QTimerEvent*) override;
};

} // namespace forma
