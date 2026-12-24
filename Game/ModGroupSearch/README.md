# Group search: connected native coordinator (G1 / R166)

Reference: current addon source39454a3. Movement/base/body/witness headers remain
byte-exact. Policy, roster and expedition differ since 2026-12-24, see below. R122/R123 are historical preparation;
their earlier missing-producer statement is superseded by this stage.

CModPackage::Regenerate calls Update before its cadence gate. Runtime.inl gathers
the actual active set and perceived allies/seen corpses, updates side memory
once per18 simulation ticks, restores/imports party GS, schedules the shared
eight-query native path budget and stages movement intents after GS commit.
Projected endpoints need a second full-path confirmation. Pending routes hold;
failed routes never become straight lines or successful arrival.

Guard/Patrol/Sentry execute CommandDuty after native motivation selection.
Leases yield to combat/fear/foreign animation, revoke duty/alarm/side changes,
and supply serial/tick feedback. Sleep suspends membership without waking the
NPC; existing GS return tickets retain its original post.

The individual AddonUpdateCorpseInvestigation producer is removed.
AddonUpdateCorpseHaul remains the only virtual-loot/pickup writer. The coordinator
selects known bodies, claims exact ID/subtype, approaches through selected duty
and waits for animation completion. The owned-clip exception validates both
identities, pointers, zone, claim, clip and deadlines and rejects foreign queues.
Restored Inspect acquires selected-duty Hold before queuing a clip. Positive GS
claims rehydrate; negative claims reapply hidden/detached server/client state
without duplicating loot. Reset never dereferences abandoned pointers or writes
GS. Save formats/constants and existing Lua radius/distance properties remain.

Evidence in the canonical workspace:
work/investigations/eirebuild-group-search-g1-20260930/REPORT.md.
One target Release Win32/x86 Build passed after an initial API adaptation
failure. One focused checker passed15 adapter scenarios/95 assertions with
explicit engine doubles plus source/artifact/preservation checks. No real world/
path pools, gameplay, device, user saves or installed writes. Diagnostic
candidate, not3/3. Full parent remains ACTIVE; G2 is separate after review.

## Fork changes, 2026-12-24

The addon treated every ally unseen for 120 s as missing, including living units
which the engine does not simulate far from the hero, and recruited the lowest IDs
of the whole side. Now Update passes living inactive units to Coordinator::Tick as
asleep: they never become missing, and a false absence from an old save is
withdrawn. SelectVolunteers takes the nearest units within 35 m of the searched
place. Found bodies, save formats and the search itself are unchanged. Tests:
tests/unit/GroupSearchTests.cpp.
