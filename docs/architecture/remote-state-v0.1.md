# Versioned remote state: foundational value types

Status: portable local model only. Not a wire ABI or new messaging framework.
VersionedState holds a fixed-size authoritative value. Revision starts at one,
increments on changes and cannot wrap. Mutating remote commands must carry
expected revision: an outdated command returns Conflict before any mutation.
Domain validation remains the service owner's responsibility. Owner-originated
changes use publish rather than compare-and-update.

RemoteState accepts whole latest-state snapshots only from the active
transport session. Revisions may skip due to coalescing; lower revisions and
inconsistent duplicate revisions are rejected. A new session invalidates the
projection but retains the old value tagged with its original session and
explicit stale status; the remote owner can restart its revision at one.
A cache can also become stale through an application freshness timer.
The UI must not treat stale values as authoritative or issue unqualified writes.

No threads, heap allocation, pointer sharing, eRPC or UART dependency.
The next stage maps concrete named service resources and snapshots to typed
IDL or monitor-channel payloads, then binds the cache to link lifecycle.
Recording and actual DMX frame events are not versioned latest-state snapshots.
