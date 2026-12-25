// SPDX-License-Identifier: MPL-2.0
// The installer tests' clock. `web/fm1ota.js` waits out the FM-1's real latencies -- two seconds for the app to
// restart into the update loader, three for a stage's device to come back, a second between looks -- and every fake
// port in these tests reboots on its own timer. What the tests assert is the protocol's ORDER (what is asked, in what
// order, what is refused, what is written), never the elapsed time, so both sides are shrunk here: the same code, the
// same interleaving (a fake port's reboot stays shorter than the host's wait, as the real one is), no minutes asleep.
// The installer page imports fm1ota.js alone and keeps the real values.
import { TIMING } from "../web/fm1ota.js";
import { ASK } from "../web/fm1ports.js";

// (FM1_SIM_MS overrides all four: the suite runs an order of magnitude faster than the real latencies, and a machine
// under load can be given more without editing the tests)
const MS = Math.max(1, Number(process.env.FM1_SIM_MS) || 10);
TIMING.poll = MS;        // how often a waiting host looks for the device
TIMING.restart = MS * 5; // the app restarting into the update loader
TIMING.write = MS * 5;   // the device taking the update command
TIMING.return = MS * 5;  // a stage's device coming back
ASK.ms = MS * 2;         // one search's window per HELLO round (a fake port answers in a millisecond)
TIMING.idle = MS * 20;   // a stage that never asks: how long before it is called stopped
TIMING.idleLong = MS * 50;   // a write stage's idle window (a 4 KiB sector loop never comes close)

export const SIM = {
  tick: 1,               // a fake port answering (a macrotask: the host's awaits still interleave as before)
  bounce: MS * 2,        // the port dropping off before it reboots
  reboot: MS * 4,        // when the fake device comes back (below TIMING.return, as the real one is)
  grace: MS * 100,       // a subprocess loader given this long to refuse before it is killed (was 3 s)
};
