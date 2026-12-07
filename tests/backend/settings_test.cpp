// The node's settings are read again on each poll until they arrive. A read can fail while the
// backend comes up (the module may not know its token yet), and the settings form waits for one.

#include "BitcoindBackend.h"
#include "logos_sdk.h"

#include <QtTest>

#include <memory>

class SettingsTest : public QObject {
    Q_OBJECT

    std::unique_ptr<LogosModules> m_modules;
    std::unique_ptr<BitcoindBackend> m_backend;

private slots:
    void cleanup() {
        m_backend.reset();
        m_modules.reset();
    }

    void aFailedReadIsAskedAgainUntilTheSettingsArrive() {
        m_modules = std::make_unique<LogosModules>();
        m_modules->bitcoind_module.failConfigReads = 1;
        m_backend = std::make_unique<BitcoindBackend>();
        m_backend->_logosCoreSetLogosModulesPtr_(m_modules.get());
        m_backend->_logosCoreSetContext_({}, {}, {});

        QTRY_VERIFY_WITH_TIMEOUT(!m_backend->configJson().isEmpty(), 10000);
        QCOMPARE(m_backend->configJson(), QStringLiteral(R"({"dataDir":"/data"})"));
        const int reads = m_modules->bitcoind_module.configReads;
        QVERIFY(reads >= 2);
        // Once they have arrived, the polls don't ask again.
        QTest::qWait(2500);
        QCOMPARE(m_modules->bitcoind_module.configReads, reads);
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "settings_test.moc"
