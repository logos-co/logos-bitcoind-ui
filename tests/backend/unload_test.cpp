// Once the app unloads, the backend starts nothing new: no poll, no settings read, no node
// operation from a slot, and not the start a resync goes on to when its reply comes late.

#include "BitcoindBackend.h"
#include "logos_sdk.h"

#include <QtTest>

#include <memory>

namespace {
QStringList g_warnings;
void capture(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (type == QtWarningMsg) g_warnings << message;
}
} // namespace

class UnloadTest : public QObject {
    Q_OBJECT

    std::unique_ptr<LogosModules> m_modules;
    std::unique_ptr<BitcoindBackend> m_backend;

    BitcoindModule& node() { return m_modules->bitcoind_module; }

    void startBackend() {
        m_backend = std::make_unique<BitcoindBackend>();
        m_backend->_logosCoreSetLogosModulesPtr_(m_modules.get());
        m_backend->_logosCoreSetContext_({}, {}, {});
        QTRY_COMPARE(m_backend->state(), QStringLiteral("stopped"));
        QTRY_VERIFY(!m_backend->configJson().isEmpty());
    }

private slots:
    void init() {
        g_warnings.clear();
        qInstallMessageHandler(capture);
        m_modules = std::make_unique<LogosModules>();
    }

    void cleanup() {
        m_backend.reset();
        m_modules.reset();
        qInstallMessageHandler(nullptr);
    }

    // The data has been moved aside when the reply comes, but the app is going: the node isn't
    // started, and that is logged.
    void aResyncOutstandingAtUnloadStartsNothing() {
        startBackend();
        m_backend->resync();
        QCOMPARE(node().operations, QStringList{QStringLiteral("resetData")});
        m_backend->_logosCoreAboutToUnload_();
        const int polls = node().statusCalls;
        node().answerOperation(true);
        QTest::qWait(100);
        QCOMPARE(node().operations, QStringList{QStringLiteral("resetData")});
        QCOMPARE(node().statusCalls, polls);
        QVERIFY(!m_backend->busy());
        QVERIFY2(g_warnings.join(u'\n').contains(QStringLiteral("isn't started")), qPrintable(g_warnings.join(u'\n')));
    }

    // A start or a stop answered after the unload doesn't poll.
    void aStartOrStopOutstandingAtUnloadPollsNothing() {
        startBackend();
        m_backend->start();
        m_backend->_logosCoreAboutToUnload_();
        const int polls = node().statusCalls;
        node().answerOperation(true);
        QTest::qWait(100);
        QCOMPARE(node().statusCalls, polls);
        QVERIFY(!m_backend->busy());

        m_backend.reset();
        m_modules = std::make_unique<LogosModules>();
        startBackend();
        m_backend->stop();
        m_backend->_logosCoreAboutToUnload_();
        const int pollsThen = node().statusCalls;
        node().answerOperation(true);
        QTest::qWait(100);
        QCOMPARE(node().statusCalls, pollsThen);
    }

    // After the unload the slots and the poll timer call nothing.
    void nothingStartsAfterTheUnload() {
        startBackend();
        m_backend->_logosCoreAboutToUnload_();
        const int polls = node().statusCalls, reads = node().configReads;
        m_backend->start();
        m_backend->stop();
        m_backend->resync();
        m_backend->saveConfig(QStringLiteral(R"({"dataDir":"/elsewhere"})"));
        m_backend->selectNetwork(QStringLiteral("regtest"));
        m_backend->refresh();
        QTest::qWait(2500);
        QVERIFY(node().operations.isEmpty());
        QVERIFY(node().configured.isEmpty());
        QCOMPARE(node().statusCalls, polls);
        QCOMPARE(node().configReads, reads);
    }
};

QTEST_GUILESS_MAIN(UnloadTest)
#include "unload_test.moc"
