# Experimental 2193 world ownership model

26.50.4 on RakNet has separately passed a retail login and world test. That
is not dual-transport evidence. No mixed-lane admission, hooks, listeners,
authentication, codecs, or production link are changed by these models.

The pinned BDS-side sender now prepares without publishing and checks the
recipient before updating world and actor state under one ingress lock.
Spawn stays reserved until the native writer returns and the peer and ledger
are rechecked. In lab.6, StartGame, item registry and biomes use a draft
attached to the exact ingress record. Only reentrant outbound calls on the
writer thread see its metadata, including recipe selection. Inbound readers
see committed milestones. A normal outer return rechecks the recipient, login
state, pack stack and player identity before publication. Exceptional or stale
returns discard the draft. This does not defer the native calls themselves
or undo a child already sent. The FIFO below remains a separate offline model.

After spawn, ChangeDimension stages a destination on the exact connection.
Only the synchronous writer uses its fresh minecart identities. Loading-screen
replies still match the committed ID until the native call returns normally
and the recipient, login and spawn state pass a second check. The ID and actor
list then change together. Abandoning an inner send restores the outer view.
Completing a newer send retires older tickets, even when IDs are reused.
These transitions have offline regression coverage. A real dimension change
with a second player present still needs verification.

- Assign an issuer-exact ticket to the original world, peer, protocol and
  ingress generation; copied tickets cannot affect a recreated issuer even
  at the same address. Keep the world barrier and queue stable and do not hold
  the ingress lock across a native callback or expensive serialization.
- The FIFO issues its own opaque parent ticket on a successful reservation.
  Keep that ticket with the corresponding barrier reservation. A serial alone
  cannot invoke, drain or retire a parent. Child receipts retain the original
  parent issuer even when the old queue has already been destroyed.
- During the original native writer, explicitly audited synchronous outbound
  callbacks may examine pending metadata. No optimistic state admits inbound
  gameplay. An original native invocation can throw or replace the peer;
  only a normal, exact return and still-current ledger can commit a milestone.
  This is evidence of invocation rather than network delivery.
- A classified dependent send can retain only its owned world body, with no
  borrowed Packet pointers, login or account data. Its exact parent FIFO opens
  only after the parent commits. Mark each detached child before actual origin
  and check again after return. Descendants stay in the same root FIFO, with
  cumulative limits for queued, detached and possibly already sent frames.
  Unknown or failed sends retire only the original local lease. Never replay a
  possibly sent prefix, issue an address-based disconnect, or drop an essential
  dependency as though it had been sent.

The deferred FIFO is still offline. Connecting it to BDS requires identifying
which native callbacks depend on the parent and reconstructing their owning
packet envelopes. Keep the original RakNet/Xbox authentication and encryption.
Independent actor, inventory, recipe, command and sound writes have their own
publication rules. Verify mixed traffic with two authorized players.

SDK-free targets:

    xmake build -P tests/pure magicstar_p2193_milestone_tests
    xmake build -P tests/pure magicstar_p2193_deferred_world_tests
    xmake run -P tests/pure magicstar_p2193_milestone_tests
    xmake run -P tests/pure magicstar_p2193_deferred_world_tests
