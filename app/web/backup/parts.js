// SPDX-License-Identifier: MPL-2.0
// One project of a backup by itself (base/web/backup/index.html's EXTRAS.parts; after LOOM 23536289's parts.js): what
// each project in a file is, and the section that marks a file holding one. The file is a .loom8 like any other, the
// other projects, the presets and the kits marked as left out (the page's PB.only), then
//   LPRJ  JSON: { from: the project it was (from 1) }
// There are no samples here, so none of upstream's account of them. tools/project_backup.py is the same from a terminal,
// and makes the same files; tests/host/project_backup_test.py holds the two to each other.
const PJ = { magic: 0x384E5352, setg: 0x47544553, head: 20, ent: 16,   // (app/container.h)
  name: 0, nameLen: 12, tempo: 12, scenes: 32 };                       // (SETG's head: settings_t past its first 8 bytes)
const pjU16 = (b, o) => b[o] | b[o + 1] << 8, pjU32 = (b, o) => (pjU16(b, o) | pjU16(b, o + 2) << 16) >>> 0;

// a project's first part (its container, any version: SETG's head has not moved): { name, bpm, scenes }, or null (none)
function pjHead(d) {
  if (!d || d.length < PJ.head || pjU32(d, 0) !== PJ.magic) return null;
  const n = pjU16(d, 6), body = PJ.head + PJ.ent * n;
  for (let i = 0; i < n && body <= d.length; i++) {
    const e = PJ.head + PJ.ent * i, at = body + pjU32(d, e + 4);
    if (pjU32(d, e) !== PJ.setg || at + PJ.scenes >= d.length) continue;
    const raw = d.subarray(at + PJ.name, at + PJ.name + PJ.nameLen), z = raw.indexOf(0);
    return { name: new TextDecoder().decode(z < 0 ? raw : raw.subarray(0, z)), bpm: pjU16(d, at + PJ.tempo) / 10, scenes: d[at + PJ.scenes] };
  }
  return { name: "", bpm: 0, scenes: 0 };                              // (held, but not read here)
}

const PARTS = {
  one: "project", tag: "LPRJ", n: 8, first: 1, per: 7,                 // (app.h APP_BACKUP_OBJS: the kits, 7 parts a slot,
  ids: Array.from({ length: 59 }, (_, i) => i + 1),                    // the user presets' two)
  rest: "Your other projects, presets and kits stay as they are.",
  describe(objs) {
    const h = pjHead(objs[0].data);
    if (!h) return null;
    return [h.name && h.name !== "NEW" ? h.name : "", h.bpm ? `${h.bpm} BPM` : "saved by another version",
            h.scenes ? `${h.scenes} scene${h.scenes === 1 ? "" : "s"}` : ""].filter(Boolean).join(", ");
  },
  async save(link, k) {
    return { sections: [{ tag: "LPRJ", data: new TextEncoder().encode(JSON.stringify({ from: k + 1 })) }], note: "" };
  },
  async restored() { return ""; },
};
const EXTRAS = Object.assign([], { parts: PARTS });
