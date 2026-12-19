// Background job tests: completion, cancellation, failure isolation, revision stamping.
#include "TestUtil.h"
#include "jobs/JobManager.h"
#include <QSignalSpy>
#include <QThread>

using namespace forma;

class TestJobs : public QObject {
    Q_OBJECT
private slots:
    void completes() {
        JobManager jm;
        JobResult got;
        bool done = false;
        jm.start("sum", 7, [](JobContext& c) {
            long long s = 0;
            for (int i = 1; i <= 1000; ++i) { s += i; c.progress = i / 1000.0; }
            return QVariant::fromValue(s);
        }, [&](const JobResult& r) { got = r; done = true; });
        QVERIFY(jm.busy());
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY(!got.failed && !got.cancelled);
        QCOMPARE(got.value.toLongLong(), 500500LL);
        QCOMPARE(got.revision, uint64_t(7));  // caller compares this with the live document revision
        QVERIFY(!jm.busy());
    }

    void cancels() {
        JobManager jm;
        JobResult got;
        bool done = false;
        int id = jm.start("spin", 1, [](JobContext& c) {
            while (!c.cancelled()) QThread::msleep(1);
            return QVariant();
        }, [&](const JobResult& r) { got = r; done = true; });
        QThread::msleep(20);
        jm.cancel(id);
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY(got.cancelled);
    }

    void failureIsReported() {
        JobManager jm;
        JobResult got;
        bool done = false;
        jm.start("throw", 1, [](JobContext&) -> QVariant { throw std::runtime_error("boom"); },
                 [&](const JobResult& r) { got = r; done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY(got.failed);
        QCOMPARE(got.error, QStringLiteral("boom"));
    }
};

QTEST_GUILESS_MAIN(TestJobs)
#include "tst_jobs.moc"
