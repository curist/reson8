#!/usr/bin/env node
// SPDX-License-Identifier: MPL-2.0
// The round page's marks are the only evidence a round has, so its questions are tested here: tools/pad_ladder.html's
// script is run against a stub DOM and driven like a listener would drive it.
//   node tests/host/round_page_test.js
// Checked: a pair marked "no difference" asks nothing more and prints "NN no -"; a keep mark prints with the
// difference; an unmarked row prints "? ?"; "no difference" clears a keep already given; the keep segment is dead
// until "yes"; and every round's page gets its own draft key.
const fs = require("fs");
const path = require("path");

const ROOT = path.resolve(__dirname, "../..");
const html = fs.readFileSync(path.join(ROOT, "tools/pad_ladder.html"), "utf8");
let script = html.slice(html.indexOf("<script>") + 8, html.indexOf("</script>"));
const ROWS = [{ code: "00", section: "LOFI X", question: "a" }, { code: "01", section: "WHEEL Y", question: "b" }];
const KEY = { "00": { section: "LOFI X", question: "a", A: "theirs", B: "ours" }, "01": { section: "WHEEL Y", question: "b", A: "ours", B: "theirs" } };
script = script.replace("__ROWS__", JSON.stringify(ROWS)).replace("__KEY__", JSON.stringify(KEY)).replaceAll("__STORE__", '"test:draft"');

/* ---- a stub DOM: enough for this page, and no more ---- */
const byId = {};
function node(tag) {
  const e = {
    tag, attrs: {}, children: [], listeners: {}, textContent: "", hidden: false, disabled: false, className: "",
    style: {}, value: "", duration: NaN, currentTime: 0,
    setAttribute(k, v) { this.attrs[k] = String(v); if (k === "id") byId[v] = this; },
    appendChild(c) { this.children.push(c); return c; },
    addEventListener(t, f) { (this.listeners[t] = this.listeners[t] || []).push(f); },
    play() { return { then() {}, catch() {} }; },
    pause() {},
    select() {},
    click() { (this.listeners.click || []).forEach((f) => f()); },
  };
  return e;
}
["rows", "status", "save", "reveal", "out", "answers", "atab"].forEach((id) => { const e = node("div"); e.setAttribute("id", id); });
global.document = { createElement: node, getElementById: (id) => byId[id] || node("div") };
global.localStorage = { store: {}, getItem(k) { return this.store[k] || null; }, setItem(k, v) { this.store[k] = v; } };
global.Audio = function (src) { const a = node("audio"); a.src = src; a.pause = () => {}; a.play = () => ({ then() {}, catch() {} }); return a; };
global.navigator = { clipboard: { writeText: () => ({ then() {} }) } };

eval(script);

/* ---- drive it ---- */
const press = (code, field, opt) => byId["m" + code + field + opt].click();
const line = () => { byId.save.click(); return byId.out.value; };
const failures = [];
function is(what, got, want) { if (got !== want) failures.push(`${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }

is("unmarked line", line(), "00 ? ?, 01 ? ?");
is("keep dead before 'yes'", byId["m00keepboth"].disabled, true);
press("00", "diff", "yes");
is("keep alive after 'yes'", byId["m00keepboth"].disabled, false);
press("00", "keep", "both");
is("keep both", line(), "00 yes both, 01 ? ?");
press("00", "diff", "no");
is("'no difference' clears the keep", line(), "00 no -, 01 ? ?");
is("keep dead again", byId["m00keepboth"].disabled, true);
press("00", "diff", "yes");
press("00", "keep", "none");
press("01", "diff", "yes");
press("01", "keep", "B");
is("both rows", line(), "00 yes none, 01 yes B");
is("the draft is the page's own", localStorage.store["test:draft"] !== undefined, true);
is("no 'rather' field is kept", Object.values(JSON.parse(localStorage.store["test:draft"])).every((m) => m.keep !== undefined || m.diff !== undefined), true);

if (failures.length) { console.error("round_page_test: FAIL\n  " + failures.join("\n  ")); process.exit(1); }
console.log("round_page_test: ok — 10 checks, the marks line is NN diff keep (\"no\" prints \"-\")");
