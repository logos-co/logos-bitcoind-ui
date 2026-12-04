import QtQuick
import QtQuick.Layouts

import Logos.Theme
import Logos.Controls
import Logos.Layouts

Item {
    id: root
    objectName: "bitcoindRoot"

    readonly property var backend: (typeof logos !== "undefined" && logos) ? logos.module("bitcoind_ui") : null
    readonly property bool ready: backend !== null

    function j(raw, fallback) { try { return raw ? JSON.parse(raw) : fallback } catch (e) { return fallback } }
    readonly property var networks: ready ? j(backend.networksJson, ["mainnet", "testnet4", "signet", "regtest"])
                                          : ["mainnet", "testnet4", "signet", "regtest"]
    readonly property string net: ready ? backend.network : "signet"
    readonly property var st: ready ? j(backend.statusJson, ({})) : ({})
    readonly property bool cfgRead: ready && backend.configJson !== ""
    readonly property var cfg: cfgRead ? j(backend.configJson, ({})) : ({})
    readonly property string nodeState: ready ? backend.state : "unavailable"
    readonly property bool running: nodeState === "running"
    readonly property bool flushing: nodeState === "flushing"
    readonly property bool stopped: nodeState === "stopped" || nodeState === "failed" || nodeState === "unavailable"
    readonly property bool active: nodeState === "starting" || running || flushing

    // The module reports -1 for a number it does not know yet.
    function num(v) { var n = Number(v); return (v === undefined || v === null || v === "" || !isFinite(n)) ? -1 : n }
    readonly property real blocks: num(st.blocks)
    readonly property real headers: num(st.headers)
    readonly property real progressRaw: num(st.verificationProgress)
    readonly property int peersOut: num(st.peersOut)
    readonly property real tipAgeSecs: num(st.tipAgeSecs)
    readonly property real uptime: num(st.uptimeSecs)
    readonly property bool initialSync: st.initialSync === true
    readonly property bool regtest: net === "regtest"
    // Blocks come every ten minutes on average; an hour without one means nothing is arriving.
    readonly property int staleAfterSecs: 3600
    // A node just started has no peers yet; give it this long before calling that a fault.
    readonly property int peerGraceSecs: 300

    // Pure, so a test can drive states a live node will not hold on demand. A node is
    // Synchronized only with an outbound peer and a tip under an hour old: Core's own
    // initial-sync flag stays false on a node that has lost its peers.
    function syncState(running, isRegtest, ibd, peers, tipAge, upSecs) {
        if (!running) return ""
        if (isRegtest) return "local"
        if (peers <= 0 && (ibd || upSecs < root.peerGraceSecs)) return "waiting"
        if (ibd) return "syncing"
        if (peers > 0 && tipAge >= 0 && tipAge < root.staleAfterSecs) return "synced"
        return peers > 0 ? "stalled" : "nopeers"
    }
    function fmtBehind(s) {
        var d = Math.floor(s / 86400)
        if (d >= 2) return d + " days"
        var h = Math.floor(s / 3600)
        return h + (h === 1 ? " hour" : " hours")
    }
    function syncLabel(s, tipAge) {
        var behind = tipAge > root.staleAfterSecs ? " · " + root.fmtBehind(tipAge) + " behind" : ""
        if (s === "synced") return "Synchronized"
        if (s === "stalled") return "Stalled" + behind
        if (s === "nopeers") return "No peers" + behind
        if (s === "waiting") return "Waiting for peers"
        if (s === "syncing") return "Syncing"
        return s === "local" ? "Local chain" : ""
    }
    readonly property string sync: syncState(running, regtest, initialSync, peersOut, tipAgeSecs, uptime)
    readonly property bool synced: sync === "synced" || sync === "local"
    readonly property bool trouble: sync === "waiting" || sync === "stalled" || sync === "nopeers"
    readonly property real percent: progressRaw >= 0 ? Math.min(100, progressRaw * 100) : -1

    function stateColour(s) {
        if (s === "running") return Theme.palette.success
        if (s === "starting" || s === "flushing" || s === "stopping") return Theme.palette.info
        if (s === "failed" || s === "unavailable") return Theme.palette.error
        return Theme.palette.textTertiary
    }
    function fmtNum(n) { return n < 0 ? "—" : Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function fmtUptime(s) {
        s = Math.max(0, s)
        var h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60)
        return h > 0 ? (h + "h " + m + "m") : (m + "m " + (s % 60) + "s")
    }
    function fmtBytes(b) {
        if (b < 0) return "—"
        if (b >= 1e9) return (b / 1e9).toFixed(1) + " GB"
        if (b >= 1e6) return (b / 1e6).toFixed(0) + " MB"
        return (b / 1e3).toFixed(0) + " kB"
    }
    function rpcPort(n) { return n === "mainnet" ? 8332 : n === "testnet4" ? 48332 : n === "signet" ? 38332 : 18443 }

    // ---- what the node opens to other programs ----
    readonly property bool exposed: active && cfg.exposeRpc === true
    readonly property string exposedLine: exposed ? "Core's RPC on 127.0.0.1:" + rpcPort(net) + ", with the cookie in the data directory"
                                                  : "Nothing. The wallet reaches the node over Logos IPC."

    // ---- private sends: the node's own transactions over the Tor that comes with Logos ----
    // A bitcoind_module from before privateSends has neither field: the switch and the row stay hidden.
    readonly property bool sendsKnown: cfg.privateSends !== undefined
    readonly property bool sendsReported: st.privateSends !== undefined
    readonly property string sendsMode: sendsReported ? String(st.privateSends) : ""
    readonly property string sendsReason: st.privateSendsReason ? String(st.privateSendsReason) : ""
    // The module's own restart to Tor's new port passes through stopped: keep saying so.
    readonly property bool sendsShown: active || sendsMode === "restart"

    // Pure, so ci/states.qml drives every mode. `mode` is status().privateSends.
    function sendsLine(mode) {
        if (mode === "on") return "Over Tor, each to a few random peers"
        if (mode === "proxy") return "Over Tor, through your proxy"
        if (mode === "off") return "The ordinary way, from this computer's IP address"
        if (mode === "unavailable") return "The ordinary way: Tor was unavailable when the node started"
        if (mode === "waiting") return "Waiting for Tor: none go out until its port is back"
        if (mode === "restart") return "Restarting to follow Tor's new port"
        return "—"
    }
    function sendsWarn(mode) { return mode === "unavailable" || mode === "waiting" }
    function sendsNotice(mode) { return sendsWarn(mode) || mode === "restart" }
    function sendsTitle(mode) {
        if (mode === "restart") return "Restarting to follow Tor's new port"
        if (mode === "waiting") return "Waiting for Tor"
        return "Your transactions are not going over Tor"
    }
    function sendsMessage(mode, reason, regtest) {
        var why = reason ? reason + ". " : ""
        if (mode === "restart")
            return why + "The node takes Tor's port only when it starts. Transactions still waiting to go out are sent "
                   + "again once it is back."
        if (mode === "waiting")
            return why + "The transactions the node is asked to send wait for Tor, and none goes out the ordinary way. "
                   + "Stopping the node now loses those still waiting."
        return why + "The node asked the Tor that comes with Logos for its SOCKS port when it started and got none, so it "
               + "sends the ordinary way. " + (regtest ? "Start it again once Tor is available."
                                                      : "Once Tor opens its port, the node restarts on its own to send over it.")
    }
    // The note beside the switch, for the form as it stands.
    function sendsNote(network, proxy, on) {
        if (proxy !== "") return "With a proxy the node always sends your transactions over Tor, through the proxy."
        if (on && network === "regtest") return "Regtest is a local chain with no onion peers: with this on, transactions do not go out."
        if (on) return "Send your transactions over Tor: each goes to a few random peers through the Tor that comes with Logos. "
                       + "The node still syncs directly."
        return "Off: your transactions go out the ordinary way, from this computer's IP address."
    }
    // The settings to save; privateSends only to a module that knows it, which refuses unknown keys.
    function withSends(config, known, on) {
        if (known) config.privateSends = on
        return config
    }

    // ---- the settings form ----
    // The form's copy of exposeRpc: the switch turns on only through its warning.
    property bool rpcOn: false
    // The form's copy of privateSends.
    property bool sendsOn: false

    function loadForm() {
        dataDirField.text = cfg.dataDir || ""
        pruneField.text = cfg.pruneMiB !== undefined ? String(cfg.pruneMiB) : ""
        dbcacheField.text = cfg.dbcacheMiB !== undefined ? String(cfg.dbcacheMiB) : ""
        mempoolField.text = cfg.maxMempoolMiB !== undefined ? String(cfg.maxMempoolMiB) : ""
        proxyField.text = cfg.proxy || ""
        categoriesField.text = (cfg.logCategories || []).join(", ")
        addNodesField.text = (cfg.addNodes || []).join(", ")
        root.rpcOn = cfg.exposeRpc === true
        root.sendsOn = cfg.privateSends === true
    }
    onCfgChanged: loadForm()

    function list(text) { return text.split(/[\s,]+/).filter(function (s) { return s !== "" }) }
    readonly property bool pruneValid: /^\d+$/.test(pruneField.text.trim())
        && (parseInt(pruneField.text.trim(), 10) === 0 || parseInt(pruneField.text.trim(), 10) >= 550)
    readonly property bool formValid: dataDirField.text.trim() !== "" && pruneValid
        && /^\d+$/.test(dbcacheField.text.trim())
        && /^\d+$/.test(mempoolField.text.trim()) && parseInt(mempoolField.text.trim(), 10) >= 5
        && !/[\s"]/.test(proxyField.text.trim()) && list(addNodesField.text).length <= 8

    function saveForm() {
        backend.saveConfig(JSON.stringify(root.withSends({
            dataDir: dataDirField.text.trim(),
            pruneMiB: parseInt(pruneField.text.trim(), 10),
            dbcacheMiB: parseInt(dbcacheField.text.trim(), 10),
            maxMempoolMiB: parseInt(mempoolField.text.trim(), 10),
            proxy: proxyField.text.trim(),
            logCategories: root.list(categoriesField.text),
            addNodes: root.list(addNodesField.text),
            exposeRpc: root.rpcOn
        }, root.sendsKnown, root.sendsOn)))
    }

    // Turning the port off needs no warning; turning it on does.
    function toggleRpc() {
        if (root.rpcOn) { root.rpcOn = false; return }
        exposeDialog.open()
    }
    function startNode() {
        if (root.net === "mainnet") { mainnetDialog.open(); return }
        backend.start()
    }

    // A start that failed on a chain Core cannot read (status().dataCorrupt) offers a resync.
    function resyncOffered(state, dataCorrupt) { return state === "failed" && dataCorrupt === true }
    function resyncTime(n) {
        if (n === "mainnet") return "Mainnet takes many hours: every block is downloaded again, about 774 GB, roughly 43 hours over Tor at 5 MB/s (an estimate)."
        if (n === "signet") return "Signet takes about 40 minutes."
        if (n === "testnet4") return "Testnet4 takes about an hour, longer on a slow connection (an estimate)."
        return "Regtest is a local chain: it starts again at block 0, in seconds."
    }
    readonly property bool resyncShown: ready && resyncOffered(nodeState, st.dataCorrupt) && !backend.busy

    // The views' QML path, which bitcoin_wallet_ui still asks on, until 0.5.
    // Through intents_module, BitcoindBackend::deliver answers instead.
    Connections {
        target: (typeof logos !== "undefined") ? logos : null
        ignoreUnknownSignals: true
        function onIntentRequested(requestId, intent, params, requesterName) {
            if (intent !== "bitcoin.node.configure") return
            var n = params && params.network ? String(params.network) : ""
            if (n !== "" && root.networks.indexOf(n) < 0) { logos.respond(requestId, false, ({}), "bad_request"); return }
            if (n !== "" && root.stopped) backend.selectNetwork(n)
            logos.respond(requestId, true, ({}), "")
        }
    }

    // The facts' labels share one column, so their values line up: as wide as the longest label
    // where the card has room, never narrower than the short ones, which then wrap the long.
    readonly property real factLabelWidth: Math.ceil(Math.max(peersLabel.implicitWidth,
                                                              Math.min(openLabel.implicitWidth, 0.4 * nodeCard.availableWidth)))

    Rectangle { anchors.fill: parent; color: Theme.palette.background }

    LogosScrollView {
        anchors.fill: parent
        anchors.margins: Theme.pageMargin(root.width)

        ColumnLayout {
            width: root.width - 2 * Theme.pageMargin(root.width)
            spacing: Theme.spacing.large

            // The network goes under the title where the line is short of room.
            LogosItemLayout {
                id: header
                Layout.fillWidth: true
                minimumContentWidth: titleRow.implicitWidth

                RowLayout {
                    id: titleRow
                    spacing: Theme.spacing.medium
                    LogosText {
                        text: "Bitcoin node"
                        font.pixelSize: Theme.typography.panelTitleText
                        font.weight: Theme.typography.weightBold
                    }
                    LogosBadge { objectName: "stateBadge"; text: root.nodeState || "checking"; color: root.stateColour(root.nodeState) }
                    Item { Layout.fillWidth: true }
                }

                meta: [
                    LogosText { text: "Network"; color: Theme.palette.textTertiary },
                    LogosComboBox {
                        id: networkCombo
                        objectName: "networkCombo"
                        model: root.networks
                        enabled: root.ready && root.stopped && !backend.busy
                        currentIndex: Math.max(0, root.networks.indexOf(root.net))
                        onActivated: function(index) { backend.selectNetwork(root.networks[index]) }
                    }
                ]
            }

            LogosFrame {
                id: nodeCard
                Layout.fillWidth: true
                backgroundColor: Theme.palette.surfaceRaised
                borderColor: Theme.palette.borderSecondary
                radius: Theme.spacing.radiusLarge
                padding: Theme.spacing.large

                contentItem: ColumnLayout {
                    spacing: Theme.spacing.medium

                    // How far the node has got, and the sync's word under it where it doesn't fit.
                    LogosItemLayout {
                        Layout.fillWidth: true
                        LogosText {
                            objectName: "heightText"
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.weight: Theme.typography.weightBold
                            text: root.running ? "Block " + root.fmtNum(root.blocks)
                                                 + (root.headers > root.blocks ? " of " + root.fmtNum(root.headers) : "")
                                  : root.nodeState === "starting" ? "Starting…"
                                  : root.flushing ? "Writing the chain state to disk…"
                                  : root.nodeState === "stopping" ? "Stopping…"
                                  : root.nodeState === "" ? "Checking…" : "Not running"
                        }
                        meta: [
                            LogosText {
                                objectName: "syncText"
                                visible: text !== ""
                                textFormat: Text.PlainText
                                color: root.trouble ? Theme.palette.warning : Theme.palette.textTertiary
                                text: root.syncLabel(root.sync, root.tipAgeSecs)
                            },
                            LogosText {
                                objectName: "syncPercent"
                                visible: root.sync === "syncing" && root.percent >= 0
                                textFormat: Text.PlainText
                                text: (Math.floor(root.percent * 10) / 10) + "%"
                            }
                        ]
                    }

                    LogosProgressBar {
                        objectName: "syncBar"
                        Layout.fillWidth: true
                        value: root.synced ? 1 : (root.percent >= 0 ? root.percent / 100 : 0)
                        trackColor: Theme.palette.borderSecondary
                        indeterminate: root.nodeState === "starting" || root.flushing || (root.running && root.percent < 0)
                        fillColor: root.synced ? Theme.palette.success : root.trouble ? Theme.palette.warning : Theme.palette.info
                    }

                    LogosText {
                        objectName: "peersNote"
                        Layout.fillWidth: true
                        visible: root.trouble
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: Theme.palette.textSecondary
                        text: root.sync === "waiting"
                              ? "No outbound peer yet, so nothing can arrive. Over Tor the first one has taken from seconds to about a minute."
                              : root.sync === "stalled"
                              ? "Peers are connected but no block has arrived for " + root.fmtBehind(root.tipAgeSecs)
                                + ". An hour without a block happens rarely; much longer means the node is not being fed."
                              : "No outbound peer is connected, so no new block can arrive until the node finds one."
                    }

                    LogosText {
                        objectName: "flushText"
                        Layout.fillWidth: true
                        visible: root.flushing
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: Theme.palette.textSecondary
                        text: "Writing the UTXO cache to disk before the node stops"
                              + (root.ready && backend.stopSecs > 0 ? ": " + backend.stopSecs + " s so far." : ".")
                              + " Mid-sync with a large cache this takes several seconds; at the tip, less than one."
                    }

                    // Two label-value pairs a row, or one where that is all that fits.
                    LogosCardGrid {
                        Layout.fillWidth: true
                        maximumColumns: 2
                        balanced: false
                        spacing: Theme.spacing.small

                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { id: peersLabel; Layout.preferredWidth: root.factLabelWidth; text: "Outbound peers"; color: Theme.palette.textTertiary }
                            LogosText { objectName: "peersText"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: root.running ? root.fmtNum(root.peersOut) : "—" }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Uptime"; color: Theme.palette.textTertiary }
                            LogosText { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: root.running ? root.fmtUptime(root.uptime) : "—" }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Last block"; color: Theme.palette.textTertiary }
                            LogosText {
                                objectName: "tipAgeText"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: !root.running || root.tipAgeSecs < 0 ? "—"
                                      : root.tipAgeSecs < 120 ? root.tipAgeSecs + " s ago"
                                      : root.tipAgeSecs < 7200 ? Math.floor(root.tipAgeSecs / 60) + " min ago"
                                      : root.fmtBehind(root.tipAgeSecs) + " ago"
                            }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Filter index"; color: Theme.palette.textTertiary }
                            LogosText { objectName: "filterText"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: root.running ? root.fmtNum(root.num(root.st.filterIndexHeight)) : "—" }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Pruned below"; color: Theme.palette.textTertiary }
                            LogosText {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: !root.running ? "—" : root.num(root.st.pruneHeight) > 0 ? "block " + root.fmtNum(root.num(root.st.pruneHeight))
                                      : root.num(root.st.pruneHeight) === 0 ? "nothing pruned" : "—"
                            }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "On disk"; color: Theme.palette.textTertiary }
                            LogosText { objectName: "sizeText"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: root.running ? root.fmtBytes(root.num(root.st.sizeOnDisk)) : "—" }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Cache"; color: Theme.palette.textTertiary }
                            LogosText {
                                objectName: "cacheText"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: !root.active ? "—" : root.num(root.st.dbcacheMiB) > 0 ? root.num(root.st.dbcacheMiB) + " MiB" : "Core's default"
                            }
                        }
                        RowLayout {
                            spacing: Theme.spacing.medium
                            LogosText { Layout.preferredWidth: root.factLabelWidth; text: "Version"; color: Theme.palette.textTertiary }
                            LogosText { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; text: root.st.version || "—" }
                        }
                    }

                    // The longer facts take the card's width, their labels in the same column.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacing.medium
                        LogosText { Layout.preferredWidth: root.factLabelWidth; Layout.alignment: Qt.AlignTop; wrapMode: Text.Wrap; text: "Data directory"; color: Theme.palette.textTertiary }
                        LogosText {
                            objectName: "dataDirText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            text: root.cfg.dataDir || "—"
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacing.medium
                        LogosText { id: openLabel; Layout.preferredWidth: root.factLabelWidth; Layout.alignment: Qt.AlignTop; wrapMode: Text.Wrap; text: "Open to other programs"; color: Theme.palette.textTertiary }
                        LogosText {
                            objectName: "exposedText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: root.exposed ? Theme.palette.warning : Theme.palette.text
                            text: root.active ? root.exposedLine : "—"
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacing.medium
                        visible: root.sendsReported
                        LogosText { Layout.preferredWidth: root.factLabelWidth; Layout.alignment: Qt.AlignTop; wrapMode: Text.Wrap; text: "Your transactions"; color: Theme.palette.textTertiary }
                        LogosText {
                            objectName: "privateSendsText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: root.sendsWarn(root.sendsMode) ? Theme.palette.warning : Theme.palette.text
                            text: root.sendsShown ? root.sendsLine(root.sendsMode) : "—"
                        }
                    }

                    LogosNotice {
                        objectName: "privateSendsNotice"
                        Layout.fillWidth: true
                        severity: root.sendsWarn(root.sendsMode) ? LogosNotice.Warning : LogosNotice.Info
                        shown: root.sendsShown && root.sendsNotice(root.sendsMode)
                        title: root.sendsTitle(root.sendsMode)
                        message: root.sendsMessage(root.sendsMode, root.sendsReason, root.regtest)
                    }

                    LogosNotice {
                        objectName: "exposedNotice"
                        Layout.fillWidth: true
                        severity: LogosNotice.Warning
                        shown: root.exposed
                        title: "An RPC port open to every program on this computer"
                        message: "Core's RPC server listens on 127.0.0.1:" + root.rpcPort(root.net)
                                 + ". Callers need the cookie in the data directory, but any program on this computer can reach the port, "
                                 + "and so can web pages in a browser on this computer."
                    }

                    LogosText {
                        objectName: "errorText"
                        Layout.fillWidth: true
                        visible: text !== ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.palette.error
                        text: !root.ready ? "The node module is not available."
                              : root.nodeState === "unavailable" ? "bitcoind_module is not answering."
                              : (backend.lastError || root.st.lastError || "")
                    }

                    LogosNotice {
                        objectName: "resyncNotice"
                        Layout.fillWidth: true
                        severity: LogosNotice.Error
                        shown: root.resyncShown
                        title: "The node's " + root.net + " data can't be read"
                        message: "Bitcoin Core stopped while starting because its stored chain or index is damaged, "
                                 + "as can happen after the app is closed abruptly. A resync moves that data aside and "
                                 + "downloads the chain again. " + root.resyncTime(root.net)
                        actions: [ LogosButton { objectName: "resyncButton"; text: "Resync this network"; onClicked: resyncDialog.open() } ]
                    }

                    LogosNotice {
                        objectName: "movedNotice"
                        Layout.fillWidth: true
                        severity: LogosNotice.Info
                        shown: root.ready && backend.movedTo !== ""
                        title: "The old " + root.net + " data was moved aside"
                        message: "It is in " + (root.ready ? backend.movedTo : "") + ". The node no longer uses it: "
                                 + "delete it to free the space once you no longer need it."
                    }

                    // The buttons stack where they don't fit in a row.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacing.medium
                        LogosButtonRow {
                            id: nodeButtons
                            Layout.fillWidth: true
                            stackOnPhone: false
                            alignment: Qt.AlignLeft
                            leftActions: [
                                LogosButton {
                                    objectName: "startButton"
                                    text: "Start"
                                    enabled: root.ready && root.stopped && !backend.busy
                                    onClicked: root.startNode()
                                },
                                LogosButton {
                                    objectName: "stopButton"
                                    text: "Stop"
                                    enabled: root.ready && (root.nodeState === "starting" || root.running) && !backend.busy
                                    onClicked: backend.stop()
                                }
                            ]
                        }
                        LogosSpinner { visible: root.ready && backend.busy; running: visible }
                    }
                }
            }

            LogosNotice {
                objectName: "mainnetNotice"
                Layout.fillWidth: true
                severity: LogosNotice.Warning
                shown: root.ready && root.net === "mainnet" && root.stopped
                title: "Before a mainnet start"
                message: "Pruned with block filters, the node keeps about 30 GB in " + (root.cfg.dataDir || "its data directory")
                         + ". Its first sync still downloads every block: about 774 GB, roughly 43 hours over Tor at 5 MB/s "
                         + "(an estimate)."
            }

            // The form keeps the page's side margins inside the card.
            LogosFrame {
                Layout.fillWidth: true
                backgroundColor: Theme.palette.surfaceRaised
                borderColor: Theme.palette.borderSecondary
                radius: Theme.spacing.radiusLarge
                topPadding: Theme.spacing.large
                bottomPadding: Theme.spacing.large
                leftPadding: 0
                rightPadding: 0

                contentItem: LogosFormLayout {
                    id: settingsForm
                    objectName: "settingsForm"
                    // As wide as the card, as the other cards' contents are.
                    maximumWidth: width
                    enabled: root.cfgRead && root.stopped && !backend.busy
                    leftActions: [ LogosButton { text: "Revert"; onClicked: root.loadForm() } ]
                    rightActions: [ LogosButton { objectName: "saveButton"; text: "Save settings"; enabled: root.formValid; onClicked: root.saveForm() } ]

                    LogosText { text: "Settings for " + root.net + " (apply on the next start)"; wrapMode: Text.Wrap; font.weight: Theme.typography.weightBold }
                    LogosFormField { label: "Data directory"; LogosTextField { id: dataDirField; objectName: "dataDirField" } }
                    LogosFormField { label: "Prune to (MiB)"; narrow: true; LogosTextField { id: pruneField; objectName: "pruneField"; placeholderText: "0 keeps every block; at least 550" } }
                    LogosFormField { label: "Cache during sync (MiB)"; narrow: true; LogosTextField { id: dbcacheField; objectName: "dbcacheField"; placeholderText: "0 is Core's default; 300 once synced" } }
                    LogosFormField { label: "Mempool (MiB)"; narrow: true; LogosTextField { id: mempoolField; objectName: "mempoolField"; placeholderText: "300" } }
                    LogosFormField { label: "Tor proxy"; narrow: true; LogosTextField { id: proxyField; objectName: "proxyField"; placeholderText: "127.0.0.1:9050" } }
                    LogosFormField { label: "Own peers"; LogosTextField { id: addNodesField; objectName: "addNodesField"; placeholderText: "host:port, up to 8" } }
                    LogosFormField { label: "Log categories"; LogosTextField { id: categoriesField; objectName: "categoriesField"; placeholderText: "net, mempool" } }

                    LogosText {
                        objectName: "proxyNote"
                        wrapMode: Text.Wrap
                        color: proxyField.text.trim() === "" && root.net !== "regtest" ? Theme.palette.warning : Theme.palette.textSecondary
                        text: root.net === "regtest"
                              ? "Regtest is a local chain: the node finds no peers unless you add your own."
                              : proxyField.text.trim() === ""
                              ? "No proxy: the node connects over clearnet, and its peers see this computer's IP address running a Bitcoin node."
                                + (root.sendsKnown ? "" : " Transactions are broadcast the ordinary way.")
                              : "Through the proxy the node reaches only onion peers, and sends your transactions over short-lived Tor connections of their own."
                    }

                    LogosFormField {
                        label: "Your transactions"
                        visible: root.sendsKnown
                        ColumnLayout {
                            spacing: Theme.spacing.tiny
                            LogosSwitch {
                                objectName: "privateSendsSwitch"
                                Layout.fillWidth: true
                                text: "Send over Tor"
                                checkable: false
                                enabled: proxyField.text.trim() === ""
                                checked: root.sendsOn || proxyField.text.trim() !== ""
                                onClicked: root.sendsOn = !root.sendsOn
                            }
                            LogosText {
                                objectName: "privateSendsNote"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                color: root.sendsOn && root.net === "regtest" && proxyField.text.trim() === ""
                                       ? Theme.palette.warning : Theme.palette.textSecondary
                                text: root.sendsNote(root.net, proxyField.text.trim(), root.sendsOn)
                            }
                        }
                    }

                    LogosText { text: "Open to other programs on this computer"; wrapMode: Text.Wrap; font.weight: Theme.typography.weightBold }
                    LogosText {
                        wrapMode: Text.Wrap
                        color: Theme.palette.textSecondary
                        text: "Off by default. The wallet does not need it: it reaches the node over Logos IPC. "
                            + "Turn it on only for another program on this computer that asks for it, such as bitcoin-cli."
                    }
                    ColumnLayout {
                        spacing: Theme.spacing.tiny
                        LogosSwitch {
                            objectName: "exposeRpcSwitch"
                            Layout.fillWidth: true
                            text: "Core's RPC server"
                            checkable: false
                            checked: root.rpcOn
                            onClicked: root.toggleRpc()
                        }
                        LogosText {
                            objectName: "exposeRpcNote"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: root.rpcOn ? Theme.palette.warning : Theme.palette.textTertiary
                            text: root.rpcOn ? "127.0.0.1:" + root.rpcPort(root.net) + " on the next start: cookie authentication, the wallet's read methods and sendrawtransaction only."
                                             : "Closed."
                        }
                    }
                }
            }

            LogosFrame {
                Layout.fillWidth: true
                backgroundColor: Theme.palette.surfaceRaised
                borderColor: Theme.palette.borderSecondary
                radius: Theme.spacing.radiusLarge
                padding: Theme.spacing.large

                contentItem: ColumnLayout {
                    spacing: Theme.spacing.small
                    LogosText { text: "Node log"; font.weight: Theme.typography.weightBold }
                    LogosText {
                        objectName: "logText"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        font.family: Theme.typography.mono
                        font.pixelSize: Theme.typography.secondaryText
                        color: Theme.palette.textTertiary
                        text: root.ready && backend.logText ? backend.logText : "No log yet."
                    }
                }
            }
        }
    }

    // The dialogs place themselves in the view: centred beside a wide page, a
    // sheet across the bottom of a phone-wide one.
    readonly property real dialogWidth: 560

    LogosWarningDialog {
        id: exposeDialog
        objectName: "exposeDialog"
        preferredWidth: root.dialogWidth
        title: "Open Core's RPC port to other programs?"
        message: "This opens Bitcoin Core's RPC server on 127.0.0.1:" + root.rpcPort(root.net) + " when the node next starts. "
                 + "Callers need the cookie Core writes in the data directory, and may use only the wallet's read methods "
                 + "and sendrawtransaction. Any program on this computer can reach the port, and so can web pages open in a "
                 + "browser on this computer. The wallet does not need it."
        leftActions: [ LogosButton { objectName: "exposeCancelButton"; text: "Cancel"; onClicked: exposeDialog.close() } ]
        rightActions: [ LogosButton { objectName: "exposeConfirmButton"; text: "Open the port"; onClicked: { root.rpcOn = true; exposeDialog.close() } } ]
    }

    LogosWarningDialog {
        id: resyncDialog
        objectName: "resyncDialog"
        preferredWidth: root.dialogWidth
        title: "Resync " + root.net + "?"
        message: "The node's " + root.net + " data directory is moved aside, not deleted, and the node starts again "
                 + "from an empty chain. " + root.resyncTime(root.net) + " Your settings stay as they are."
        leftActions: [ LogosButton { objectName: "resyncCancelButton"; text: "Cancel"; onClicked: resyncDialog.close() } ]
        rightActions: [ LogosButton { objectName: "resyncConfirmButton"; text: "Resync"; onClicked: { resyncDialog.close(); backend.resync() } } ]
    }

    LogosWarningDialog {
        id: mainnetDialog
        objectName: "mainnetDialog"
        preferredWidth: root.dialogWidth
        title: "Start a mainnet node?"
        message: "Pruned with block filters, it keeps about 30 GB in " + (root.cfg.dataDir || "its data directory") + ". "
                 + "Its first sync still downloads every block: about 774 GB, roughly 43 hours over Tor at 5 MB/s "
                 + "(an estimate). You can stop it and carry on later."
        leftActions: [ LogosButton { objectName: "mainnetCancelButton"; text: "Cancel"; onClicked: mainnetDialog.close() } ]
        rightActions: [ LogosButton { objectName: "mainnetConfirmButton"; text: "Start"; onClicked: { mainnetDialog.close(); backend.start() } } ]
    }
}
