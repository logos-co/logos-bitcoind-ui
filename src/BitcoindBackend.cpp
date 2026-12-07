#include "BitcoindBackend.h"

#include "logos_sdk.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include <cmath>
#include <memory>
#include <utility>

namespace {
constexpr int kPollMs = 2000;
constexpr int kStartTimeoutMs = 30000;
// stop() writes the cache first: seconds at the tip, longer mid-sync with a large cache.
constexpr int kStopTimeoutMs = 180000;
constexpr int kLogLines = 80;
constexpr int kIntentCallMs = 10000;
// How long a delivery waits for the node's first status before it is answered as things stand.
constexpr int kWaitMs = 3 * kPollMs;
// An answer sent as the app unloads: the unload doesn't wait longer than this.
constexpr int kUnloadCallMs = 2000;
const QString kConfigureIntent = QStringLiteral("bitcoin.node.configure");
const QStringList kNetworks = {QStringLiteral("mainnet"), QStringLiteral("testnet4"),
                               QStringLiteral("signet"), QStringLiteral("regtest")};

bool isStopped(const QString& s) {
    return s == QLatin1String("stopped") || s == QLatin1String("failed") || s == QLatin1String("unavailable");
}

QString toJson(const QVariantMap& m) {
    return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Compact));
}
QString describe(const QString& e) { return e.isEmpty() ? QStringLiteral("unknown error") : e; }
QString describe(const logos::CallError& e) { return describe(QString::fromStdString(e.message)); }

// The module refuses a setting of the wrong type, and a JSON number arrives here as a double.
QVariantMap integral(QVariantMap m) {
    for (auto it = m.begin(); it != m.end(); ++it) {
        const double d = it->toDouble();
        if (it->typeId() == QMetaType::Double && std::floor(d) == d) *it = QVariant::fromValue<qint64>(qint64(d));
    }
    return m;
}

// Core's lines are "2026-10-10T23:47:30Z message" (or with microseconds); keep the time of day.
QString compactLog(const QString& raw) {
    static const QRegularExpression line(QStringLiteral(
        "^\\d{4}-\\d\\d-\\d\\dT(\\d\\d:\\d\\d:\\d\\d)(?:\\.\\d+)?Z\\s+(.*)$"));
    QStringList out;
    for (const QString& l : raw.trimmed().split(u'\n')) {
        const auto m = line.match(l);
        out << (m.hasMatch() ? m.captured(1) + QStringLiteral("  ") + m.captured(2) : l);
    }
    return out.join(u'\n');
}
}

BitcoindBackend::BitcoindBackend(QObject* parent) : BitcoindBackendSimpleSource(parent) {
    setNetwork(QStringLiteral("signet"));
    setNetworksJson(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(kNetworks)).toJson(QJsonDocument::Compact)));
    m_wait.setSingleShot(true);
    m_wait.setInterval(kWaitMs);
    connect(&m_wait, &QTimer::timeout, this, [this] { configureWaiting(true); });
}

void BitcoindBackend::onContextReady() {
    // The callback runs on the IPC read stack, so it only queues.
    modules().bitcoind_module.onBitcoindStateChanged([this](QString payload) {
        QTimer::singleShot(0, this, [this, payload] {
            applyStatus(QJsonDocument::fromJson(payload.toUtf8()).object().toVariantMap());
        });
    });
    m_poll = new QTimer(this);
    m_poll->setInterval(kPollMs);
    connect(m_poll, &QTimer::timeout, this, [this] { poll(); });
    m_poll->start();
    m_stopClock = new QTimer(this);
    m_stopClock->setInterval(1000);
    connect(m_stopClock, &QTimer::timeout, this, [this] { setStopSecs(int(m_stopSince.elapsed() / 1000)); });
    poll();  // reads the settings too
}

void BitcoindBackend::applyStatus(QVariantMap st) {
    QString state = st.value("state").toString();
    if (state.isEmpty()) return;
    // Until the module starts writing the cache, a stop in flight still reads "running".
    if (m_stopping && state == QLatin1String("running")) state = QStringLiteral("flushing");
    st.insert("state", state);
    setState(state);
    setStatusJson(toJson(st));
    const QString running = st.value("network").toString().toLower();
    if (!running.isEmpty() && state != QLatin1String("stopped") && state != QLatin1String("failed")
        && running != network()) {
        setNetwork(running);  // show the node that is actually running
        setConfigJson({});
        loadConfig();
    }
    m_statusKnown = true;
    configureWaiting();
}

void BitcoindBackend::poll() {
    if (!isContextReady()) return;
    // A settings read can fail while the backend comes up, and the form waits for one: ask
    // again on each poll until they arrive.
    if (configJson().isEmpty()) loadConfig();
    modules().bitcoind_module.statusAsyncResult([this](logos::AsyncResult<QVariantMap> r) {
        if (!r.ok()) { setState(QStringLiteral("unavailable")); return; }
        applyStatus(r.value);
    });
    modules().bitcoind_module.logTailAsyncResult(kLogLines, [this](logos::AsyncResult<QString> r) {
        if (r.ok()) setLogText(compactLog(r.value));
    });
}

void BitcoindBackend::loadConfig() {
    if (!isContextReady()) return;
    const QString n = network();
    modules().bitcoind_module.getConfigAsyncResult(n, [this, n](logos::AsyncResult<QVariantMap> r) {
        if (r.ok() && n == network()) setConfigJson(toJson(r.value));
    });
}

void BitcoindBackend::selectNetwork(QString n) {
    if (n == network()) return;
    setNetwork(n);
    setMovedTo({});
    setConfigJson({});  // the form waits for this network's settings rather than show the last one's
    setLastError({});
    loadConfig();
}

void BitcoindBackend::saveConfig(QString configJson) {
    if (!isContextReady()) return;
    const QString n = network();
    const QVariantMap cfg = integral(QJsonDocument::fromJson(configJson.toUtf8()).object().toVariantMap());
    modules().bitcoind_module.configureAsyncResult(n, cfg, [this, n](logos::AsyncResult<LogosResult> r) {
        if (!r.ok()) { setLastError(describe(r.error)); return; }
        if (!r.value.success) { setLastError(describe(r.value.error.toString())); return; }
        setLastError({});
        if (n == network()) setConfigJson(toJson(r.value.value.toMap()));
    });
}

void BitcoindBackend::start() {
    if (!isContextReady() || busy()) return;
    setBusy(true);
    setLastError({});
    startNetwork();
}

// The node's data is the module's: it moves the chain aside, and only while no node runs.
void BitcoindBackend::resync() {
    if (!isContextReady() || busy()) return;
    setBusy(true);
    setLastError({});
    const QString n = network();
    modules().bitcoind_module.resetDataAsyncResult(n, [this, n](logos::AsyncResult<LogosResult> r) {
        QString why;
        if (!r.ok()) why = describe(r.error);
        else if (!r.value.success) why = describe(r.value.error.toString());
        if (!why.isEmpty() || n != network()) {
            setBusy(false);
            setLastError(why.isEmpty() ? QString() : QStringLiteral("Could not move the data aside: ") + why);
            poll();
            return;
        }
        setMovedTo(r.value.value.toMap().value("movedTo").toString());
        startNetwork();
    });
}

// Under busy(): the start half of start() and resync().
void BitcoindBackend::startNetwork() {
    modules().bitcoind_module.startAsyncResult(network(), [this](logos::AsyncResult<LogosResult> r) {
        setBusy(false);
        if (!r.ok()) setLastError(describe(r.error));
        else if (!r.value.success) setLastError(describe(r.value.error.toString()));
        poll();
    }, Timeout(kStartTimeoutMs));
}

void BitcoindBackend::stop() {
    if (!isContextReady() || busy()) return;
    setBusy(true);
    m_stopping = true;
    m_stopSince.start();
    setStopSecs(0);
    m_stopClock->start();
    modules().bitcoind_module.stopAsyncResult([this](logos::AsyncResult<LogosResult> r) {
        setBusy(false);
        m_stopping = false;
        m_stopClock->stop();
        setStopSecs(0);
        if (!r.ok()) setLastError(describe(r.error));
        poll();
    }, Timeout(kStopTimeoutMs));
}

void BitcoindBackend::refresh() {
    loadConfig();
    poll();
}

// A hand-off: Basecamp has raised the app, so take it and answer once this returns.
QString BitcoindBackend::deliver(const QString& dispatch, const QString& intent,
                                 const QString& paramsJson, const QString&) {
    if (intent != kConfigureIntent || !isContextReady()) return QStringLiteral("{\"ok\":false}");
    const QString network = QJsonDocument::fromJson(paramsJson.toUtf8()).object()
                                .value(QStringLiteral("network")).toString();
    QMetaObject::invokeMethod(this, [this, dispatch, network] {
        if (m_unloading) { answer(dispatch, false, QStringLiteral("failed"), kUnloadCallMs); return; }
        m_waiting.append({dispatch, network});
        configureWaiting();
    }, Qt::QueuedConnection);
    return QStringLiteral("{\"ok\":true}");
}

// Whether the node is stopped is known from the first status that answers; a failed one says
// only that the module didn't. Deliveries wait for it, at most kWaitMs, and are then answered as
// things stand.
void BitcoindBackend::configureWaiting(bool waited) {
    if (m_waiting.isEmpty()) return;
    if (!m_statusKnown && !waited) {
        if (!m_wait.isActive()) m_wait.start();
        return;
    }
    m_wait.stop();
    const QList<Waiting> waiting = std::exchange(m_waiting, {});
    for (const Waiting& w : waiting) configure(w.dispatch, w.network);
}

// The network asked for is shown if the node is stopped, as the network picker is.
void BitcoindBackend::configure(const QString& dispatch, const QString& network) {
    const bool known = network.isEmpty() || kNetworks.contains(network);
    if (known && !network.isEmpty() && isStopped(state())) selectNetwork(network);
    answer(dispatch, known, known ? QString() : QStringLiteral("bad_request"), kIntentCallMs);
}

// Being brought here is the whole request, so the answer is sent once: one that fails is logged,
// and a refusal (intents_module no longer holds the delivery) is final. `done` runs once
// intents_module has replied, or the call has failed.
void BitcoindBackend::answer(const QString& dispatch, bool ok, const QString& error, int timeoutMs,
                             std::function<void()> done) {
    modules().bind_intents(QStringLiteral("intents_module"))
        .respondAsyncResult(dispatch, ok, QStringLiteral("{}"), error,
                            [dispatch, done](logos::AsyncResult<QString> r) {
            if (!r.ok())
                qWarning().noquote() << "bitcoind_ui: answering" << kConfigureIntent << dispatch
                                     << "failed:" << describe(r.error);
            else if (!QJsonDocument::fromJson(r.value.toUtf8()).object().value(QStringLiteral("ok")).toBool())
                qWarning().noquote() << "bitcoind_ui: intents_module refused the answer to"
                                     << kConfigureIntent << dispatch << r.value;
            if (done) done();
        }, Timeout(timeoutMs));
}

// The deliveries still waiting are answered failed: the app went before it could act on them. The
// unload is done once intents_module has replied to each; one that comes after is answered at once.
LogosShutdown BitcoindBackend::aboutToUnload() {
    m_unloading = true;
    m_wait.stop();
    if (m_poll) m_poll->stop();
    const QList<Waiting> waiting = std::exchange(m_waiting, {});
    // One count per answer, and one for this call, so an answer that ends at once can't finish
    // the unload before the last is sent.
    auto left = std::make_shared<int>(1);
    const auto done = [this, left] {
        if (--*left == 0) unloadFinished();
    };
    for (const Waiting& w : waiting) {
        ++*left;
        answer(w.dispatch, false, QStringLiteral("failed"), kUnloadCallMs, done);
    }
    return --*left > 0 ? LogosShutdown::Asynchronous : LogosShutdown::Synchronous;
}
