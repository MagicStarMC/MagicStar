# Native transport owner contract (SDK-free model)

This is the consumer-side contract for a future supported BDS owner adapter,
not a transport implementation. The model creates no listeners, opens no
sockets, links no BDS/LL SDK and has no runtime or install entry point. With
no supported provider the default coordinator returns Unavailable.

- Both engine-native paths must report the same owner, world and epoch and
  preserve their original authentication. The owner issues the opaque
  ticket and leases. Existing listeners can be observed, not controlled by
  this consumer. The upstream owner must publish both prepared routes in a
  single atomic commit or publish neither; sequential host calls cannot
  emulate this requirement.
- Only the exact original ticket can release its own preparations/observers.
  Review the owner scope again after commit before reporting Ready. Every
  abort, quiesce, drain and detach step rechecks that exact scope; if the
  scope replaced it, the old ticket is read-only. Retain CleanupPending
  until upstream can prove the exact old ticket retired, never using a
  reused numeric token from the new scope. Local dispatch stops on entering
  teardown. Verify the detach phase, not just a successful return.
- The adapter must serialize lifecycle operations and callback validation on
  the owner scheduler, independently enforce the required scope in every
  mutation, expose exact-ticket retirement or Unknown, and verify both the
  registration and native connection generations. Native transport acceptance
  is not application authentication. The adapter/scheduler must outlive the
  coordinator; finish explicit stop() before destruction. Same-scheduler
  synchronous feedback cannot enter another coordinator operation; defer
  lifecycle retries until the outer operation returns. After an event is
  validated, recheck the owner scope before reporting authentication.
- There is no supported implementation known for the pinned SDK. This
  compile-only contract must not be used to replace native objects, loosen
  authentication or claim two retail clients can join.

Pure xmake target (use an empty scratch build directory):

    xmake f -P tests/pure -p windows -a x64 -m release
    xmake build -P tests/pure magicstar_native_transport_pair_tests
    xmake run -P tests/pure magicstar_native_transport_pair_tests

Official source: [Mojang NetherNet signaling guide, section 5.1](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/main/additional_docs/NetherNetOnboardingGuide.md),
[LL v26.60.9 NetworkSessionOwner.h](https://raw.githubusercontent.com/LiteLDev/LeviLamina/v26.60.9/src/mc/network/NetworkSessionOwner.h),
[LL v26.60.14 NetworkSessionOwner.h](https://raw.githubusercontent.com/LiteLDev/LeviLamina/v26.60.14/src/common/common/mc/network/NetworkSessionOwner.h).
The newer createNetworkSession signature is not a two-listener attach/detach
or original-player delegation contract.


### 同代撤销与权限的最后检查

- 即使 owner 范围、世界和连接代次没变，验证过程中也可能撤销同一对入口。
  接受回调前需在 native 当前性检查返回后，查询这张确切票据仍为 `Active`，
  然后复核作用域。查询本身是同一 owner 调度器上的无副作用快照。
- 提供者的当前性检查在返回时仍需核对真实注册、连接代次和认证阶段，即使
  中途同步调用了生命周期事件。未知的租约权限不是“可借用”或“可持有”：
  不提交任一路，只回滚已验证的本票据，保留原有监听。
- SDK-free 测试中两项守卫分别移除均能重现失败。这个合同尚未接到 BDS，
  既不会创建监听，也不是同服或正版验证的验收证据。

## MagicStar-managed transport candidate (not enabled)

Keep stock NetherNet as the BDS-managed entry. Test whether MagicStar can own
the RakNet listener and hand a real transport peer to the same BDS network
system. This candidate does not require the second listener to be constructed
by BDS; it does require BDS to receive the original login, authenticate it
online, and negotiate the original application encryption itself. A listener
or packet forward alone does not meet that requirement.

1. Prove an exact same-owner, same-scheduler peer admission and destruction
   interface. The available incoming callback symbol is a starting point,
   not proof that BDS routes handshake completion, egress and close to a
   separately managed peer.
2. Keep the candidate off until each of those operations is proved for the
   exact peer generation. Accept no fallback to anonymous or proxy-verified
   sessions, shared storage, or a synthetic handshake receipt.
3. In an authorized isolation lab, test original 2225 RakNet and NetherNet
   together first. Make secondary startup fail and prove the primary remains
   available. Only then enable translation, verify the retail 2193/2259
   combination, and run the F017 acceptance checks.

The previously tested native-only design remains a separate candidate.
Neither is currently ready for deployment or real-client acceptance.

### Return-path gate for the managed RakNet candidate

- Existing send-side checks in PacketEgress.cpp only establish that the
  connection table still contains the expected batched peer and generation.
  They do not establish that BDS uses a MagicStar-owned leaf for actual send.
- ConnectionClose.cpp uses the server handler for its player route. On the
  other route it falls back to NetworkSystem::mRemoteConnector, which is
  singular. Prove both close paths independently; do not route a managed
  RakNet close through the stock NetherNet connector by default.
- A managed connection is eligible only after its exact owner, transport,
  peer and generation are known. Missing or stale managed ownership must not
  fall back to either connector. Unmanaged connections keep the stock path.
- Do not count an incoming callback return as authentication or as proof of
  bidirectional ownership. Keep all routing changes disabled until original
  BDS online login, original encryption, outbound delivery and complete
  teardown of the same peer can be verified in an isolated run.

### F012 loopback preflight

Run `python -B tools/check_managed_raknet.py` on Windows x64 with loopback
TCP and UDP available on an ephemeral port, Go, Zig, LLVM, the LL 26.60.9 server SDK, prelink
0.8.8 and the server.17 runtime data. The script builds in a temporary
directory. It verifies the pinned Go dependency and patches a private copy
to retain the accepted client's GUID, compare the two handshake GUIDs and
avoid stale map deletion and a shutdown race. The listener can repeat a lost
second reply for the same pending handshake. A full receive queue closes
only the affected connection. The shared cache is unchanged.

The test loads the Go DLL, connects a real RakNet dialer on loopback and
checks port conflicts, exact native 2225 settings bytes, protocol admission,
bidirectional fragmented payloads, client and server disconnects, generation
isolation and rebinding. TCP is a control listener only. The test exchanges
no login or credential material. The lab provides two RakNet slots. Writes
use reliable ordered delivery. The Go DLL must remain loaded for process life.

The separate C++ link test builds a NetworkPeer leaf and RakNetSlot against
the pinned server imports. It does **not** load that PE. The slot calls the
original incoming callback and checks both the batch and leaf control blocks
in the connection chain. It reports transport loss only while that chain
still matches and stops the secondary on uncertainty. Attached describes
the chain only. The default production target excludes these files.

In the isolated BDS lab, check the scheduler and shutdown hooks on the
actual NetherNet owner, the 0xfe boundary, identifier lookup, application
handshake, encryption and both server-initiated close paths. Check that a
lost peer is removed exactly once and never reaches the singular NetherNet
connector. The Go peer does
not populate LL's native RakPeer address table. Do not use its fallback
address for identity or access policy. Leave translation and the production
switch disabled until the two native clients pass together.

The [2225 lab build and acceptance log](managed-raknet-lab.md) tracks
the opt-in listener, authenticated world entry and mixed-session trials.
The two directions of a mixed reconnect require separate evidence with
the other player still in the same world.
