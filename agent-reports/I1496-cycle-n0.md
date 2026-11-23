# I1496 UP-Cycle with n==0 (static read, no rig)

Result: no path in UP-Cycle.mcc loops, divides by zero or returns a bad size when entries are NULL. Root cause NOT found in the class.

Every n==0 path (plugins/shared/mcc/src/class/mui_aacycle_class.c):
- aacycle_new :270 loop guarded by entries != NULL; n=0; active=0 (valid(0,0) false).
- AskMinMax :102 for-loop runs 0 times; widest=0; mui_aa_cycle_min_w (map/mui_aa.c:519) = 2*pad_x+gap+chev_w, a positive finite width. Heights from metrics. Sane.
- Draw: text only under `if (d->n > 0)` (:~147); chevron loop bounded by chev_h (4).
- Popup: aacycle_open_popup :169 returns when n<=0; row hook bounds-checks row<n.
- Key: mui_aa_cycle_step (map/mui_aa.c:533) returns 0 when n<=0 (no modulo by zero); set() rejects via mui_aa_cycle_valid.
- Existing host test tests/ui/mui_aa_test.c:648 already covers step/valid at n=0.

Likely real cause of the reported freeze: the demo/test program, not the class. See I1496b2 (agent-reports/I1496b-demo-crash.md): updemo uses a NULL IntuitionBase (LockPubScreen at -510 with a6=0 gives FFFFFE02); ONLY99 without any class also kills the rig. A packer-agent freeze with a hand-written caller omitting entries is probably the same class of caller bug. Unverified: needs a rig repro with a fixed demo/caller.

Change: AutoDoc (docs/up.autodoc) and up.h comment now state entries are optional; empty cycle draws no text, opens no popup, ignores Up/Down. No code change (none needed).
