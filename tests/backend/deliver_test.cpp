// bitcoin.node.configure through BitcoindBackend::deliver(), as intents_module delivers it, with
// fakes of the generated SDK (fakes/): the answer goes back once, and one intents_module doesn't
// take is logged, never sent again. One that comes before the first status that answers waits
// for it, a little while at most; one still waiting when the app unloads is answered failed.

#include "BitcoindBackend.h"
#include "logos_sdk.h"

#include <QtTest>

#include <memory>

namespace {
QStringList g_warnings;
void capture(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (type == QtWarningMsg) g_warnings << message;
}
bool logged(const QString& dispatch) {
    for (const QString& w : g_warnings)
        if (w.contains(QStringLiteral("bitcoin.node.configure")) && w.contains(dispatch)) return true;
    return false;
}
} // namespace

class DeliverTest : public QObject {
    Q_OBJECT

    std::unique_ptr<LogosModules> m_modules;
    std::unique_ptr<BitcoindBackend> m_backend;

    void startBackend() {
        m_backend = std::make_unique<BitcoindBackend>();
        m_backend->_logosCoreSetLogosModulesPtr_(m_modules.get());
        m_backend->_logosCoreSetContext_({}, {}, {});
    }

    QString deliver(const QString& dispatch, const QString& intent, const QString& params) {
        return m_backend->deliver(dispatch, intent, params, QStringLiteral("requester_backend"));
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

    void answersOnce() {
        startBackend();
        QCOMPARE(deliver("d-1", "bitcoin.node.configure", R"({"network":"regtest"})"), QString(R"({"ok":true})"));
        QTRY_COMPARE(m_modules->responds.size(), 1);
        const Intents::Respond r = m_modules->responds.first();
        QCOMPARE(r.module, QStringLiteral("intents_module"));
        QCOMPARE(r.dispatch, QStringLiteral("d-1"));
        QVERIFY(r.ok);
        QVERIFY(r.error.isEmpty());
        QTest::qWait(200);
        QCOMPARE(m_modules->responds.size(), 1);
        QVERIFY2(g_warnings.isEmpty(), qPrintable(g_warnings.join(u'\n')));
    }

    void anUnknownNetworkIsABadRequest() {
        startBackend();
        QCOMPARE(deliver("d-2", "bitcoin.node.configure", R"({"network":"moonnet"})"), QString(R"({"ok":true})"));
        QTRY_COMPARE(m_modules->responds.size(), 1);
        QVERIFY(!m_modules->responds.first().ok);
        QCOMPARE(m_modules->responds.first().error, QStringLiteral("bad_request"));
    }

    void anotherIntentIsRefusedAndNotAnswered() {
        startBackend();
        QCOMPARE(deliver("d-3", "bitcoin.wallet.unlock", "{}"), QString(R"({"ok":false})"));
        QTest::qWait(200);
        QVERIFY(m_modules->responds.isEmpty());
    }

    // The respond call fails (no reply in its time): the hand-off has happened, so it is logged.
    void aFailedAnswerIsLogged() {
        startBackend();
        m_modules->intentsAnswers = {Intents::Answer::CallFailed};
        deliver("d-4", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTRY_VERIFY2(logged("d-4"), qPrintable(g_warnings.join(u'\n')));
    }

    // intents_module no longer holds the delivery: final, so logged and not sent again, though a
    // second respond would be taken.
    void aRefusalIsLoggedAndNotRetried() {
        startBackend();
        m_modules->intentsAnswers = {Intents::Answer::Refused};
        deliver("d-5", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTRY_VERIFY2(logged("d-5"), qPrintable(g_warnings.join(u'\n')));
        QTest::qWait(500);
        QCOMPARE(m_modules->responds.size(), 1);
    }

    // Until the first status the backend doesn't know whether the node is stopped: a delivery
    // then waits for it, and a stopped node shows the network asked for.
    void aDeliveryBeforeTheFirstStatusWaitsForIt() {
        m_modules->bitcoind_module.holdStatus = true;
        startBackend();
        deliver("d-6", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTest::qWait(200);
        m_modules->bitcoind_module.answerStatus({{QStringLiteral("state"), QStringLiteral("stopped")}});
        QTRY_COMPARE(m_modules->responds.size(), 1);
        QVERIFY(m_modules->responds.first().ok);
        QCOMPARE(m_backend->network(), QStringLiteral("regtest"));
    }

    // ...and a node that is running keeps showing its own network.
    void aDeliveryBeforeTheFirstStatusOfARunningNodeKeepsItsNetwork() {
        m_modules->bitcoind_module.holdStatus = true;
        startBackend();
        deliver("d-7", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTest::qWait(200);
        m_modules->bitcoind_module.answerStatus({{QStringLiteral("state"), QStringLiteral("running")},
                                                 {QStringLiteral("network"), QStringLiteral("testnet4")}});
        QTRY_COMPARE(m_modules->responds.size(), 1);
        QVERIFY(m_modules->responds.first().ok);
        QCOMPARE(m_backend->network(), QStringLiteral("testnet4"));
    }

    // A status that fails says only that the module didn't answer, not that the node is stopped:
    // the delivery keeps waiting for one that answers.
    void aFailedFirstStatusKeepsTheDeliveryWaiting() {
        m_modules->bitcoind_module.holdStatus = true;
        startBackend();
        deliver("d-8", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTest::qWait(100);
        m_modules->bitcoind_module.failHeldStatus();
        QTest::qWait(300);
        QVERIFY(m_modules->responds.isEmpty());
        m_modules->bitcoind_module.answerStatus({{QStringLiteral("state"), QStringLiteral("running")},
                           {QStringLiteral("network"), QStringLiteral("testnet4")}});
        QTRY_COMPARE(m_modules->responds.size(), 1);
        QVERIFY(m_modules->responds.first().ok);
        QCOMPARE(m_backend->network(), QStringLiteral("testnet4"));
    }

    // ...but not for long: with no status that answers, it is answered as things stand once the
    // wait is over. The module being unavailable counts as a stopped node, as in the picker.
    void aDeliveryIsAnsweredWhenTheWaitIsOver() {
        m_modules->bitcoind_module.holdStatus = true;
        startBackend();
        deliver("d-9", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTest::qWait(100);
        m_modules->bitcoind_module.failHeldStatus();
        QTRY_COMPARE_WITH_TIMEOUT(m_modules->responds.size(), 1, 10000);
        QVERIFY(m_modules->responds.first().ok);
        QCOMPARE(m_backend->network(), QStringLiteral("regtest"));
    }

    // A delivery still waiting when the app unloads is answered failed: the app went before it
    // could act. The unload is done once that answer has been sent.
    void aDeliveryWaitingAtUnloadIsAnsweredFailed() {
        m_modules->bitcoind_module.holdStatus = true;
        startBackend();
        bool finished = false;
        m_backend->_logosCoreSetUnloadFinished_([&finished] { finished = true; });
        deliver("d-10", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTest::qWait(100);
        QVERIFY(m_backend->_logosCoreAboutToUnload_() == LogosShutdown::Asynchronous);
        QCOMPARE(m_modules->responds.size(), 1);
        QVERIFY(!m_modules->responds.first().ok);
        QCOMPARE(m_modules->responds.first().error, QStringLiteral("failed"));
        QTRY_VERIFY(finished);
    }

    // With nothing waiting the unload is done at once, and a delivery after it is answered failed.
    void aDeliveryAfterUnloadIsAnsweredFailed() {
        startBackend();
        QVERIFY(m_backend->_logosCoreAboutToUnload_() == LogosShutdown::Synchronous);
        deliver("d-11", "bitcoin.node.configure", R"({"network":"regtest"})");
        QTRY_COMPARE(m_modules->responds.size(), 1);
        QVERIFY(!m_modules->responds.first().ok);
        QCOMPARE(m_modules->responds.first().error, QStringLiteral("failed"));
        QCOMPARE(m_backend->network(), QStringLiteral("signet"));
    }
};

QTEST_GUILESS_MAIN(DeliverTest)
#include "deliver_test.moc"
