// At a phone's width the page is one column that scrolls down, and nothing on
// it passes the view's right edge or the edge of the card it sits in: the
// header, the node's card with a running node and every notice it can show,
// the mainnet notice and the settings. The three dialogs are sheets across the
// bottom of a phone-wide view and the network dropdown one of a phone-wide
// window. Widened again, the network is beside the title, the buttons are in a
// row, the settings' labels beside their fields, and nothing is a sheet. Every
// test file shares one window size, so this narrows the view itself. Run with
// `nix run .#ui-tests`.
import { resolve } from "node:path";

const root = process.env.LOGOS_QT_MCP || new URL("../result-mcp", import.meta.url).pathname;
const { test, run } = await import(resolve(root, "test-framework/framework.mjs"));

// What the app gets in a 390 px window beside Basecamp's sidebar.
const PHONE = 290;
const DESKTOP = 1100;
const DIALOGS = ["mainnetDialog", "exposeDialog", "resyncDialog"];

async function evalOnObject(app, objectName, expression) {
  const match = ((await app.findByProperty("objectName", objectName)).matches ?? [])[0];
  if (!match) throw new Error(`no ${objectName}`);
  const res = await app.inspector.send("evaluate", { objectId: match.id, expression });
  if (res.error) throw new Error(`${objectName}: ${expression}: ${res.error}`);
  return res.result;
}
// Evaluated in the context of the view's root, so its ids resolve.
const evalOn = (app, expression) => evalOnObject(app, "bitcoindRoot", expression);

async function waitUntil(app, expression, description, timeout = 10000) {
  await app.waitFor(async () => {
    if (await evalOn(app, expression) !== true) throw new Error(`not yet: ${expression}`);
  }, { timeout, interval: 250, description });
}

// The outermost visible items whose right edge passes the view's, or the right
// edge of the bordered box they sit in: a card, a notice, a field.
const PAST_THE_EDGE = `(function () {
  var out = [];
  function name(it) { return (it.objectName ? it.objectName + " " : "") + String(it).replace(/\\(0x.*$/, "").replace(/_QMLTYPE_\\d+/, ""); }
  function bordered(it) {
    if (it.border !== undefined && it.border !== null && it.border.width > 0) return true;
    var bg = it.background;
    return !!bg && bg.border !== undefined && bg.border !== null && bg.border.width > 0;
  }
  function walk(it, limit, box) {
    if (!it || !it.visible || it.width <= 0) return;
    var right = it.mapToItem(root, 0, 0).x + it.width;
    if (right > limit + 1) {
      out.push(name(it) + " to " + Math.round(right) + " past " + box + " at " + Math.round(limit));
      return;
    }
    if (it.contentWidth !== undefined && it.flickableDirection !== undefined && it.contentWidth > it.width + 1)
      return;
    var inBox = bordered(it);
    for (var i = 0; i < it.children.length; i++)
      walk(it.children[i], inBox ? right : limit, inBox ? name(it) : box);
  }
  walk(root, root.width, "the view");
  return JSON.stringify(out);
})()`;

// Laid out again after a change, then nothing past an edge.
async function nothingPastTheEdge(app, what) {
  let past = [];
  await app.waitFor(async () => {
    past = JSON.parse(await evalOn(app, PAST_THE_EDGE));
    if (past.length) throw new Error(past.join(", "));
  }, { timeout: 5000, interval: 250, description: `${what} inside the view` });
}

// A dialog is a sheet as wide as the view, or centred and not, as asked.
async function dialogs(app, sheet) {
  for (const d of DIALOGS) {
    await evalOnObject(app, d, "open()");
    await app.waitFor(async () => {
      if (await evalOnObject(app, d, "opened") !== true) throw new Error("not open");
    }, { timeout: 5000, interval: 100, description: `${d} open` });
    const got = await evalOnObject(app, d, "sheet");
    const width = await evalOnObject(app, d, "width");
    const view = await evalOn(app, "root.width");
    await evalOnObject(app, d, "close()");
    await app.waitFor(async () => {
      if (await evalOnObject(app, d, "visible") !== false) throw new Error("still open");
    }, { timeout: 5000, interval: 100, description: `${d} closed` });
    if (got !== sheet) throw new Error(`${d}: sheet ${got} in a ${view} px view`);
    if (width > view + 1) throw new Error(`${d}: ${width} px wide in a ${view} px view`);
  }
}

// A dropdown measures its window's overlay, so that is what is narrowed here.
// The view doesn't import QtQuick.Controls, so it is found as the window's
// content item's QQuickOverlay child rather than as Overlay.overlay.
const OVERLAY = `(function () {
  var kids = Window.window.contentItem.children;
  for (var i = 0; i < kids.length; i++)
    if (String(kids[i]).indexOf("QQuickOverlay") === 0) return kids[i];
  throw new Error("no overlay");
})()`;
async function dropdown(app, overlayWidth, sheet) {
  const full = await evalOnObject(app, "networkCombo", `${OVERLAY}.width`);
  if (overlayWidth) await evalOnObject(app, "networkCombo", `${OVERLAY}.width = ${overlayWidth}`);
  try {
    await evalOnObject(app, "networkCombo", "popup.open()");
    await app.waitFor(async () => {
      if (await evalOnObject(app, "networkCombo", "popup.opened") !== true) throw new Error("not open");
    }, { timeout: 5000, interval: 100, description: "the network dropdown open" });
    const got = await evalOnObject(app, "networkCombo", "sheet");
    await evalOnObject(app, "networkCombo", "popup.close()");
    if (got !== sheet) throw new Error(`the network dropdown: sheet ${got}`);
  } finally {
    if (overlayWidth) await evalOnObject(app, "networkCombo", `${OVERLAY}.width = ${full}`);
  }
}

test("narrow width: the view comes up with the node stopped and its settings read", async (app) => {
  await waitUntil(app, "root.ready && root.stopped && root.cfgRead", "the node's state and settings", 60000);
});

test("narrow width: at a phone's width the page fits, the network under the title", async (app) => {
  await evalOn(app, `root.width = ${PHONE}`);
  await nothingPastTheEdge(app, "the page");
  await waitUntil(app, "header.wrapped", "the network under the title", 5000);
  await waitUntil(app, "!settingsForm.labelsBeside", "the settings' labels above their fields", 5000);
});

test("narrow width: the network dropdown is a sheet in a phone-wide window", async (app) => {
  await dropdown(app, 360, true);
});

test("narrow width: the three dialogs are sheets across a phone-wide view", async (app) => {
  await dialogs(app, true);
});

test("narrow width: on mainnet, its notice and settings fit a phone", async (app) => {
  await evalOn(app, `root.backend.selectNetwork("mainnet")`);
  await waitUntil(app, `root.net === "mainnet" && root.cfgRead`, "mainnet's settings");
  await waitUntil(app, "root.ready && root.stopped && root.net === 'mainnet'", "the mainnet notice's state");
  await nothingPastTheEdge(app, "the page on mainnet");
});

test("narrow width: a running regtest node, and every notice the card can show, fit a phone", async (app) => {
  await evalOn(app, `root.backend.selectNetwork("regtest")`);
  await waitUntil(app, `root.net === "regtest" && root.cfgRead`, "regtest's settings");
  await evalOn(app, "root.backend.start()");
  await waitUntil(app, `root.running && root.sync === "local"`, "a running regtest node", 60000);
  await nothingPastTheEdge(app, "the running node's card");
  for (const n of ["resyncNotice", "movedNotice", "exposedNotice", "privateSendsNotice"])
    await evalOnObject(app, n, "shown = true");
  for (const n of ["flushText", "peersNote"]) await evalOnObject(app, n, "visible = true");
  await evalOnObject(app, "errorText", `text = "Could not move the data aside: the data directory is on a read-only file system"`);
  await nothingPastTheEdge(app, "the card with every notice");
});

test("narrow width: widened again, the desktop layout, and no sheets", async (app) => {
  await evalOn(app, `root.width = ${DESKTOP}`);
  await nothingPastTheEdge(app, "the page");
  await waitUntil(app, "!header.wrapped && !nodeButtons.stacked && settingsForm.labelsBeside",
    "the desktop layout", 5000);
  await dialogs(app, false);
  await dropdown(app, 0, false);
});

run();
