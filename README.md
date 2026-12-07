# logos-bitcoind-ui

`bitcoind_ui` manages the Bitcoin node (Bitcoin Core) that `bitcoind_module` runs in-process:
start and stop it, watch it sync, change its settings per network, choose whether it sends your
transactions over Tor, its Tor proxy and whether it opens Core's RPC port to other programs, and
read its log. Built on the Logos Design
System, like the Zcash and Monero node apps it follows.

```bash
nix build .#install        # -dev variant, for Basecamp's standalone mode
nix build .#lgx
```

- **Status:** the state and last error, the block height against the best header, a progress
  bar from Core's verification progress during initial sync, outbound peers, uptime, the age of
  the last block, the filter index height, the prune height, size on disk, the cache in use and
  the version.
  - **Synchronized** needs an outbound peer and a tip under an hour old: Core's initial-sync
    flag stays false on a node that has lost its peers, the trap the Monero node's
    `synchronized` flag set.
  - A node out of initial sync with peers but an older tip reads **Stalled · N hours behind**;
    with no peer, **No peers**.
  - A node that has no peer yet, during initial sync or in its first five minutes, reads
    **Waiting for peers**. Regtest reads **Local chain**.
- **Your transactions:** what the running node does with the transactions it is asked to send,
  from `status().privateSends`: over Tor, each to a few random peers (the Tor that comes with
  Logos); over Tor through your proxy; or the ordinary way. When the node wanted Tor but found no
  SOCKS port at start (`unavailable`), or Tor's port closed after it started (`waiting`: none go
  out until it is back), the row turns to a warning and a notice says why, from
  `privateSendsReason`. When Tor's port moves, or opens after an `unavailable` start, the module
  restarts the node on its own to use it (`restart`): the row reads **Restarting to follow Tor's
  new port** and a notice says why, through the few seconds the node is stopped.
- **Stop** goes through `bitcoind_module`'s `stop()`, which writes the UTXO cache first: the
  card shows "Writing the chain state to disk…" with the seconds so far, then "Stopping…".
- **Resync this network:** when a start fails because Core can't read its stored chain or index
  (`status().dataCorrupt`, for instance after the app was killed mid-write), the card shows Core's
  error and offers a resync. It asks first and says how long it takes: signet about 40 minutes,
  mainnet many hours. Then `bitcoind_module`'s `resetData(network)` moves the network's data
  directory aside, without deleting it, and the node starts again from an empty chain. A notice
  says where the old copy is, so you can delete it. Other failures, such as a lock held by
  another process, a full disk or a bad setting, show only the error.
- **Disk:** before a mainnet start the view says, and asks: pruned with block filters the node
  keeps about 30 GB, but its first sync downloads every block, about 774 GB, roughly 43 hours
  over Tor at 5 MB/s (an estimate).
- **Settings**, per network, applied on the next start and locked while the node runs: data
  directory, prune target, the cache during initial sync (300 MiB once a run has reached the
  tip), mempool size, the Tor proxy, up to eight peers of one's own, and log categories.
  Without a proxy the view warns that the node goes over clearnet.
- **Send over Tor** (`privateSends`), on by default except on regtest: with no proxy, the node
  sends your transactions with Core's private broadcast through the Tor that comes with Logos,
  each to a few random peers on connections of its own, while it still syncs directly. With a
  proxy the switch is locked on: the node always sends through the proxy. On regtest, which has
  no onion peers, the view warns that with it on transactions do not go out. A
  `bitcoind_module` from before the setting reports no `privateSends`: the switch and the status
  row stay hidden, and the form never sends the key, which such a module would refuse.
- **Open to other programs:** `exposeRpc` is off by default and turns on only through a
  warning: Core's RPC server on 127.0.0.1, cookie authentication, the wallet's read methods and
  `sendrawtransaction` only, but reachable by any program on this computer and by web pages
  in a browser on it. The status card says when the port is open. The wallet never needs it.
- **Log:** the last 80 lines of `debug.log`.

The view polls `status()` and the log tail every 2 s, and applies `bitcoindStateChanged` as it
arrives: the event marks state changes, while blocks and peers move between them. The settings
are read on the first poll, and again on each one until a read succeeds: the form waits for them.
One read is out at a time, and a reply from before a switch of network or a save is dropped, so
a slow read can't reset the form.

## Backend

The backend (`BitcoindBackend`, `src/BitcoindBackend.rep`) runs as the core module
`bitcoind_ui_backend` (`"backend": "module"`), loaded when the app opens and callable only by
its view and `intents_module`. It keeps nothing on disk: the node's data and settings are
`bitcoind_module`'s.

## Intents

The app **provides** `bitcoin.node.configure` (handoff). A request may carry
`{"network": "mainnet"}`; if the node is stopped the view switches to that network. A
network it doesn't know is a `bad_request`. Until a status call has answered, the backend can't
tell whether the node is stopped, so a request waits for one, 6 s at most, and is then answered as
things stand. A request still waiting when the app unloads is answered `failed`, as is one that
comes during the unload. The unload waits until `intents_module` has replied to the answer of
every request the backend took, or the call has timed out. Once it is done, a request is refused:
the host may tear the backend down before an answer could go out. Once the app unloads the backend starts nothing new,
not even the start a resync goes on to.

Only the backend answers it, when `intents_module` delivers it (`BitcoindBackend::deliver`). The
view doesn't answer on Basecamp's QML path, so an app that asks from its view (`logos.request`)
gets no answer: ask from your backend. CI fails if the view asks or answers an intent itself.
The answer is sent once. If the call fails, or `intents_module` refuses it because it no longer
holds the delivery, the backend logs it and doesn't send it again.

`tests/intents.mjs` asks from another app's backend, `tests/fixtures/node_configure_requester`,
which `nix run .#ui-tests` installs beside this app. `nix flake check` (`checks.<system>.intent-provider`)
checks that the backend module takes deliveries and that its `metadata.json` provides the hand-off.
`checks.<system>.backend-tests` (`tests/backend`, in CI) builds `BitcoindBackend` against fakes of
the SDK the builder generates and drives `deliver()`, with `intents_module` taking, failing and
refusing the answer and with requests that come before a status has answered or as the app
unloads, while answers are still out. It fails the first settings read to check that the polls
ask again, holds reads across polls, a save and switches of network, and unloads with a resync,
a start or a stop still out.

## UI tests

`nix run .#ui-tests` runs `tests/*.mjs` in Basecamp: the backend loads as a core module
(`backend-module.mjs`), `bitcoin.node.configure` goes through `intents_module` (`intents.mjs`),
and at a phone's width nothing on the page passes the view's or its card's edge, with a running
regtest node and every notice shown, and the dialogs and the network dropdown are bottom sheets
(`narrow-width.mjs`). `LOGOS_BASECAMP_DEV=<logos-basecamp-dev>` skips building Basecamp.

## Checks

```bash
qmllint -I <qt qml> -I <logos-design-system>/src/qml -W 0 --unqualified disable src/qml/Main.qml
QT_QPA_PLATFORM=offscreen qml -I <qt qml> -I <logos-design-system>/src/qml ci/construct.qml   # VIEW-READY
QT_QPA_PLATFORM=offscreen qml -I <qt qml> -I <logos-design-system>/src/qml ci/states.qml      # STATES-OK
doctests/run.sh    # Basecamp's standalone mode, a regtest node, offline
```

CI runs the three QML checks twice: against the design system Basecamp master ships, and
against Basecamp 0.4.0's (b632215), the oldest Basecamp the view supports.

`ci/states.qml` drives the pure `syncState`/`syncLabel` through every status a live node will
not hold on demand, and the private-sends functions through every `privateSends` mode, the
switch's notes and what the form saves, and when a resync is offered and the time it quotes; it also checks that the switch and the status row stay
hidden when the module reports no `privateSends`. CI runs the build, the backend tests, the secret-PROP rule, these three checks and the Windows
cross build. The doctest marks its platforms: on Windows the nix step gives way to staged
cross builds (Basecamp's `app-standalone-portable`, both `install-portable` trees), and the rest
runs under Git Bash. Its Windows half passed on Windows 10.0.26200 on 2026-10-11: 21 of 21
actions, every screenshot rendered. The doctest opens the app in Basecamp's standalone mode with
`bitcoind_module` beside it, starts and stops a regtest node, and checks the mainnet notice and
the RPC warning. It then damages the regtest block index and opens the app again: the start
fails, the resync is offered, and confirming it brings the node back at block 0 with the old
chain moved aside. `BITCOIND_MODULE=<flake ref> doctests/run.sh` runs it against a module
branch.
