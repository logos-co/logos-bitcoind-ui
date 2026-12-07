// The node's settings are read again on each poll until they arrive. A read can fail while the
// backend comes up (the module may not know its token yet), and the settings form waits for one.
// One read is out at a time, and a reply from before a switch of network or a save is dropped:
// the form reloads whenever the settings change, and would lose what the person typed.

#include "BitcoindBackend.h"
#include "logos_sdk.h"

#include <QtTest>

#include <memory>

namespace {
QString settingsOf(const char* network) {
    return QStringLiteral(R"({"dataDir":"/data/%1"})").arg(QLatin1String(network));
}
} // namespace

class SettingsTest : public QObject {
    Q_OBJECT

    std::unique_ptr<LogosModules> m_modules;
    std::unique_ptr<BitcoindBackend> m_backend;

    BitcoindModule& node() { return m_modules->bitcoind_module; }

    void startBackend() {
        m_backend = std::make_unique<BitcoindBackend>();
        m_backend->_logosCoreSetLogosModulesPtr_(m_modules.get());
        m_backend->_logosCoreSetContext_({}, {}, {});
    }

private slots:
    void init() { m_modules = std::make_unique<LogosModules>(); }

    void cleanup() {
        m_backend.reset();
        m_modules.reset();
    }

    void aFailedReadIsAskedAgainUntilTheSettingsArrive() {
        node().failConfigReads = 1;
        startBackend();

        QTRY_VERIFY_WITH_TIMEOUT(!m_backend->configJson().isEmpty(), 10000);
        QCOMPARE(m_backend->configJson(), settingsOf("signet"));
        const int reads = node().configReads;
        QVERIFY(reads >= 2);
        // Once they have arrived, the polls don't ask again.
        QTest::qWait(2500);
        QCOMPARE(node().configReads, reads);
    }

    // A slow read: the polls don't send another while it is out.
    void aSlowReadIsNotOverlapped() {
        node().holdConfigReads = true;
        startBackend();
        QCOMPARE(node().configReads, 1);
        QTest::qWait(4500);  // two polls
        QCOMPARE(node().configReads, 1);
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), settingsOf("signet"));
    }

    // A read sent before a save and answered after it would bring back the settings the save
    // replaced: it is dropped.
    void aReadAnsweredAfterASaveIsDropped() {
        startBackend();
        QTRY_COMPARE(m_backend->configJson(), settingsOf("signet"));
        node().holdConfigReads = true;
        m_backend->refresh();
        QCOMPARE(node().configReads, 2);
        m_backend->saveConfig(QStringLiteral(R"({"dataDir":"/saved"})"));
        QTRY_COMPARE(m_backend->configJson(), QStringLiteral(R"({"dataDir":"/saved"})"));
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), QStringLiteral(R"({"dataDir":"/saved"})"));
        QTest::qWait(2500);
        QCOMPARE(node().configReads, 2);
    }

    // A switch while a read is out, even back to the network it was for: its reply is dropped, and
    // the network shown is read once it is in, not alongside it.
    void aSwitchDuringAReadDropsItsReply() {
        node().holdConfigReads = true;
        startBackend();                                          // reads signet's
        m_backend->selectNetwork(QStringLiteral("regtest"));
        m_backend->selectNetwork(QStringLiteral("signet"));
        QCOMPARE(node().configReads, 1);
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), QString());
        QCOMPARE(node().configReads, 2);
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), settingsOf("signet"));

        m_backend->selectNetwork(QStringLiteral("regtest"));     // and to another network
        QCOMPARE(node().configReads, 3);
        m_backend->selectNetwork(QStringLiteral("mainnet"));
        QCOMPARE(node().configReads, 3);
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), QString());
        node().answerConfigRead();
        QCOMPARE(m_backend->configJson(), settingsOf("mainnet"));
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "settings_test.moc"
