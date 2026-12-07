#pragma once

// The logos_sdk.h logos-module-builder generates for bitcoind_ui_backend, faked: the calls
// BitcoindBackend makes, with the generated signatures (`nix build .#generate`). bitcoind_module
// answers status() and takes every other call without answering; intents_module records each
// respond and answers it, from the event loop, with the next of the test's answers (taken, once
// they run out).

#include <QCoreApplication>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <functional>
#include <string>
#include <utility>

#include "logos_module_context.h"

struct Timeout {
    Timeout() = default;
    explicit Timeout(int ms) : ms(ms) {}
    int ms = 0;
};

namespace logos {
struct CallError {
    std::string code;
    std::string message;
    std::string origin;
    bool ok() const { return code.empty(); }
};
template <typename T>
struct AsyncResult {
    T value{};
    CallError error;
    bool ok() const { return error.ok(); }
};
} // namespace logos

struct LogosResult {
    bool success = false;
    QVariant value;
    QVariant error;
};

struct BitcoindModule {
    // Its answers are posted to `events`, so those still pending when a test ends go with it
    // rather than reach the next test's backend.
    QObject events;
    template <typename... A> bool onBitcoindStateChanged(A&&...) { return true; }
    // status() answers `status`, from the event loop. While holdStatus, the calls wait for
    // answerStatus(), which answers them and stops holding, or failHeldStatus(), which fails them.
    QVariantMap status{{QStringLiteral("state"), QStringLiteral("stopped")}};
    bool holdStatus = false;
    QList<std::function<void(logos::AsyncResult<QVariantMap>)>> heldStatus;
    void answerHeldStatus(const logos::AsyncResult<QVariantMap>& r) {
        const auto held = std::exchange(heldStatus, {});
        for (const auto& cb : held) cb(r);
    }
    void answerStatus(const QVariantMap& s) {
        status = s;
        holdStatus = false;
        logos::AsyncResult<QVariantMap> r;
        r.value = s;
        answerHeldStatus(r);
    }
    void failHeldStatus() {
        logos::AsyncResult<QVariantMap> r;
        r.error = {"call_failed", "auth token not recognized", "bitcoind_module"};
        answerHeldStatus(r);
    }
    template <typename Cb, typename... A> void statusAsyncResult(Cb cb, A&&...) {
        if (holdStatus) { heldStatus.append(cb); return; }
        logos::AsyncResult<QVariantMap> r;
        r.value = status;
        QMetaObject::invokeMethod(&events, [cb, r] { cb(r); }, Qt::QueuedConnection);
    }
    template <typename... A> void logTailAsyncResult(A&&...) {}
    // Fails the first failConfigReads reads, then answers; counts them in configReads.
    int failConfigReads = 0;
    int configReads = 0;
    template <typename Cb, typename... A> void getConfigAsyncResult(const QString&, Cb cb, A&&...) {
        ++configReads;
        logos::AsyncResult<QVariantMap> r;
        if (failConfigReads > 0) {
            --failConfigReads;
            r.error = {"call_failed", "auth token not recognized", "bitcoind_module"};
        } else {
            r.value = {{QStringLiteral("dataDir"), QStringLiteral("/data")}};
        }
        QMetaObject::invokeMethod(&events, [cb, r] { cb(r); }, Qt::QueuedConnection);
    }
    template <typename... A> void configureAsyncResult(A&&...) {}
    template <typename... A> void resetDataAsyncResult(A&&...) {}
    template <typename... A> void startAsyncResult(A&&...) {}
    template <typename... A> void stopAsyncResult(A&&...) {}
};

struct Intents {
    // How intents_module answers a respond: it takes it, refuses it (it no longer holds the
    // delivery), or the call fails (no reply within its timeout).
    enum class Answer { Taken, Refused, CallFailed };
    struct Respond {
        QString module, dispatch;
        bool ok;
        QString dataJson, error;
    };

    QString module;
    QList<Answer>* answers = nullptr;
    QList<Respond>* responds = nullptr;
    QObject* events = nullptr;  // the answers are posted here

    void respondAsync(const QString& dispatch, bool ok, const QString& dataJson, const QString& error,
                      std::function<void(QString)> callback, Timeout = Timeout()) {
        const Answer a = next(dispatch, ok, dataJson, error);
        // The generated respondAsync hands a failed call over as an empty reply.
        const QString reply = a == Answer::Taken     ? QStringLiteral("{\"ok\":true}")
                            : a == Answer::Refused   ? QStringLiteral("{\"ok\":false}")
                                                     : QString();
        QMetaObject::invokeMethod(events, [callback, reply] { callback(reply); },
                                  Qt::QueuedConnection);
    }
    void respondAsyncResult(const QString& dispatch, bool ok, const QString& dataJson, const QString& error,
                            std::function<void(logos::AsyncResult<QString>)> callback, Timeout = Timeout()) {
        const Answer a = next(dispatch, ok, dataJson, error);
        logos::AsyncResult<QString> r;
        if (a == Answer::CallFailed) r.error = {"call_failed", "timed out", module.toStdString()};
        else r.value = a == Answer::Taken ? QStringLiteral("{\"ok\":true}") : QStringLiteral("{\"ok\":false}");
        QMetaObject::invokeMethod(events, [callback, r] { callback(r); },
                                  Qt::QueuedConnection);
    }

private:
    Answer next(const QString& dispatch, bool ok, const QString& dataJson, const QString& error) {
        responds->append({module, dispatch, ok, dataJson, error});
        return answers->isEmpty() ? Answer::Taken : answers->takeFirst();
    }
};

struct LogosModules {
    BitcoindModule bitcoind_module;
    QList<Intents::Answer> intentsAnswers;  // for the next responds, in order
    QList<Intents::Respond> responds;

    QObject events;                         // the intents answers still pending when a test ends go with it

    Intents bind_intents(const QString& moduleName) { return Intents{moduleName, &intentsAnswers, &responds, &events}; }
};
