#pragma once

#include "logos_module_context.h"
#include "rep_BitcoindBackend_source.h"

#include <QElapsedTimer>
#include <QList>
#include <QTimer>
#include <QVariantMap>

#include <functional>

// Every bitcoind_module call is made here; the QML renders. The event carries state changes
// at once; the poll carries blocks and peers, which move without one.
class BitcoindBackend : public BitcoindBackendSimpleSource, public LogosModuleContext {
    Q_OBJECT
public:
    explicit BitcoindBackend(QObject* parent = nullptr);

    void selectNetwork(QString network) override;
    void saveConfig(QString configJson) override;
    void start() override;
    void stop() override;
    void resync() override;
    void refresh() override;

    // intents_module's delivery of bitcoin.node.configure; the generated glue
    // lets no one else call it.
    QString deliver(const QString& dispatch, const QString& intent,
                    const QString& paramsJson, const QString& requester);

protected:
    void onContextReady() override;
    LogosShutdown aboutToUnload() override;

private:
    void poll();
    void loadConfig();
    void applyStatus(QVariantMap st);
    void startNetwork();
    void configure(const QString& dispatch, const QString& network);
    void configureWaiting(bool waited = false);
    void answer(const QString& dispatch, bool ok, const QString& error, int timeoutMs,
                std::function<void()> done = {});

    QTimer* m_poll = nullptr;
    QTimer* m_stopClock = nullptr;
    QElapsedTimer m_stopSince;
    bool m_stopping = false;
    // Deliveries waiting for the first status that answers, when the node's state is known.
    struct Waiting { QString dispatch, network; };
    QList<Waiting> m_waiting;
    bool m_statusKnown = false;
    QTimer m_wait;
    bool m_unloading = false;  // aboutToUnload() ran: a delivery now is answered failed at once
};
