"""Build a loopback gameplay probe against one prepared, version-pinned Go lab module."""
from __future__ import annotations

import argparse
from enum import Enum
from hashlib import sha256
import json
import os
import re
from pathlib import Path
import subprocess

TEMPLATE = Path(__file__).with_name("probe.go.in")
CLIENTS = (685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898,
           924, 944, 975, 1001, 2168, 2193, 2225, 2259)
# Published reports use the immutable 1.1.0 matrix. Development probes are opt-in.
CLIENTS_120 = (589, 594, 618, 622, 630, 649, 662, 671)
PROBE_CLIENTS = CLIENTS_120 + CLIENTS
RAKNET_CLIENTS = tuple(v for v in PROBE_CLIENTS if v != 2259)
PROFESSIONS = ("leatherworker", "farmer", "armorer", "butcher", "cartographer", "cleric", "fisherman",
               "fletcher", "librarian", "mason", "shepherd", "toolsmith", "weaponsmith")


class Transport(Enum):
    RAKNET = "raknet"
    NETHERNET = "nethernet"
    DUAL = "dual"  # BDS topology only, each client always selects one wire transport.


def render(version: int, module: Path, transport: Transport = Transport.RAKNET, *,
           host_protocol: int | None = None) -> str:
    if transport == Transport.DUAL:
        raise ValueError("a probe requires exactly one transport")
    if version not in PROBE_CLIENTS:
        raise ValueError("unknown protocol")
    if host_protocol == 819 and version == 2259 and transport != Transport.NETHERNET:
        raise ValueError("2259 requires the NetherNet probe")
    source = TEMPLATE.read_text(encoding="utf-8")
    if transport == Transport.NETHERNET:
        if version != 2259:
            raise ValueError("NetherNet probe requires the reviewed 2259 module")
        source = source.replace("PROBE_NET_IMPORT", '''"github.com/df-mc/go-nethernet"
    "github.com/pion/webrtc/v4"
    "log/slog"''')
        source = source.replace("PROBE_ENDPOINTS", 'var localPeer,serverPeer string')
        # go-nethernet accepts a bare HTTP origin, even "/" is a path.
        # A loopback HTTP origin alone does not constrain the ICE candidates.
        source = source.replace("    c,e:=PROBE_DIAL", '''    minecraft.RegisterNetwork("nethernet-loop",func(l *slog.Logger)minecraft.Network{
        se:=webrtc.SettingEngine{}
        se.SetIncludeLoopbackCandidate(true)
        se.SetNetworkTypes([]webrtc.NetworkType{webrtc.NetworkTypeUDP4})
        local:=func(ip net.IP)bool{return ip.Equal(net.IPv4(127,0,0,1))}
        se.SetIPFilter(local)
        se.SetRemoteIPFilter(local)
        return minecraft.NetherNet{Log:l,Dialer:nethernet.Dialer{API:webrtc.NewAPI(webrtc.WithSettingEngine(se))}}
    })
    c,e:=d.DialContext(ctx,"nethernet-loop","http://"+addr)''')
        # NetherNet addresses contain ICE candidates, not host:port strings.
        # Learn the direction from the client's first request, without retaining IDs.
        source = source.replace("PROBE_DIRECTION", """from,to:=src.(*nethernet.Addr).NetworkID,dst.(*nethernet.Addr).NetworkID
            if localPeer=="" {
                if id!=193 || from=="" || to=="" || from==to {panic("unidentified NetherNet peers")}
                localPeer,serverPeer=from,to
            }
            if from==serverPeer && to==localPeer {direction="down";idx=id
            } else if from!=localPeer || to!=serverPeer {panic("NetherNet peer changed")}""")
    else:
        source = source.replace("    PROBE_NET_IMPORT\n", "").replace("    PROBE_ENDPOINTS\n", "")
        source = source.replace("PROBE_DIAL", 'd.DialContext(ctx,"raknet",addr)')
        source = source.replace("PROBE_DIRECTION",
                                'if _,p,_:=net.SplitHostPort(src.String()); p==port { direction="down"; idx=id }')
    envelope = ""
    # The local 1.21 modules use the modern transport envelope for synthetic
    # offline identities. No online identity, signed chain or game account.
    for name in ("Wave2ModernEnvelope", "Wave3ModernEnvelope"):
        if host_protocol != 819 and "login." + name in (module / "main.go").read_text(encoding="utf-8"):
            envelope = f'login.{name} = mode != "stock"'
    source = source.replace("PROBE_PROTOCOL", str(version)).replace("PROBE_ENVELOPE", envelope)
    device = f'"{0x4D530000 + version:032x}"' if version >= 924 else f'"b561e36a-4547-49f1-af4d-{version:012d}"'
    replica = ""
    if version in CLIENTS_120:
        replica = """if replica:=os.Getenv("MS_ROSTER_REPLICA"); replica!="" {
            n,err:=strconv.Atoi(replica)
            if err!=nil || n<1 || n>5 || mode!="soak" {panic("invalid local roster replica")}
            identity+=10000*n
        }"""
        device = 'fmt.Sprintf("b561e36a-4547-49f1-af4d-%012d",identity)'
    source = source.replace("PROBE_REPLICA", replica)
    # Today's Cereal writer can reject a legacy Windows player before the
    # packet reaches the send hook. Keep a Windows peer in every live matrix.
    platform = "DeviceOS:protocol.DeviceWin10," if version == 712 else ""
    source = source.replace("PROBE_DEVICE", device).replace("PROBE_PLATFORM", platform)
    flag = ("input.InputData |= packet.InputFlagPerformBlockActions" if version <= 748
            else "input.InputData.Set(packet.InputFlagPerformBlockActions)")
    actions = "[]protocol.PlayerBlockAction{action}"
    if version >= 2168:
        actions = f"protocol.Option({actions})"
    source = source.replace("PROBE_BREAK_FLAG", flag).replace("PROBE_BLOCK_ACTIONS", actions)
    source = source.replace("PROBE_TRIGGER", "tx.TriggerType=1" if version >= 712 else "")
    # Only the pinned 2259 writer here emits all twelve floats and the actor ID.
    prediction = ""
    if version == 2259:
        prediction = """if mode=="soak" && t%200==0 {
                    report:=&packet.ClientMovementPredictionSync{
                        ActorFlags:protocol.NewBitset(protocol.EntityDataFlagCount),
                        BoundingBoxScale:1,BoundingBoxWidth:0.6,BoundingBoxHeight:1.8,MovementSpeed:0.1,
                        Health:20,Hunger:20,FrictionModifier:1,AirDragModifier:1,EntityUniqueID:c.GameData().EntityUniqueID,
                    }
                    if err:=c.WritePacket(report);err!=nil{fmt.Println("prediction_error",err);return}
                    fmt.Println("prediction",t)
                }"""
    source = source.replace("PROBE_PREDICTION", prediction)
    travel = ""
    if version >= 2168:
        travel = """if step!=0 {
            direction:=float32(1)
            if step<0 {direction=-1;input.InputData.Set(packet.InputFlagDown)} else {input.InputData.Set(packet.InputFlagUp)}
            input.MoveVector[1]=direction
            input.AnalogueMoveVector[1]=direction
        }"""
    source = source.replace("PROBE_TRAVEL", travel)
    for action in ("Start", "End"):
        code = ""
        if version >= 712:
            code = ("c.WritePacket(&packet.ServerBoundLoadingScreen{Type:packet.LoadingScreenType" +
                    action + ",LoadingScreenID:v.LoadingScreenID})")
        source = source.replace("PROBE_LOADING_" + action.upper(), code)
    if version == 589:
        source = source.replace("protocol.NewReader(body,0,false)", "protocol.NewReader(body,0)")
        source = source.replace("packet.NewServerPool()", "packet.NewPool()")
    if version < 622:
        source = source.replace("Reason:14,HideDisconnectionScreen:true", "HideDisconnectionScreen:true")
    if version < 649:
        source = source.replace("!requestedNether && v.Dimension==1 &&", "!requestedNether &&")
    if version < 662:
        source = source.replace(" && v.PredictionType==0", "")
    if version <= 671:
        source = source.replace("WindowID:win,ContainerType:kind", "WindowID:win")
    if version <= 686:
        source = source.replace("s.Container.ContainerID", "s.ContainerID")
        source = source.replace(", NumberOfCrafts:1", "")
    if version <= 712:
        source = source.replace("ci.Container.ContainerID", "ci.ContainerID")
    if version >= 2168:
        source = source.replace("range v.Recipes", "range v.ShapedRecipes").replace("len(v.Recipes)", "len(v.ShapedRecipes)")
        source = source.replace("if r,ok:=entry.(*protocol.ShapedRecipe);ok && r.RecipeID", "if entry.RecipeID")
        source = source.replace("gold=r.RecipeNetworkID", "gold=entry.RecipeNetworkID")
        source = source.replace("planks=r.RecipeNetworkID", "planks=entry.RecipeNetworkID")
    return source


def event_reader(source: str) -> str:
    # Stock 1.21.20.03 emits an interacted actor ID before InteractionType.
    # Cloudburst's v671 writer agrees. Older Go readers skipped that field.
    declaration = "type EntityInteractEvent struct {"
    writer = "func (e *EntityInteractEvent) Marshal(r IO) {"
    if source.count(declaration) != 1 or source.count(writer) != 1:
        raise ValueError("unrecognized entity interaction event")
    if "r.Varint64(&e.InteractedEntityID)" in source:
        return source
    if "InteractedEntityID" in source:
        raise ValueError("partially modified entity interaction decoder")
    return source.replace(declaration, declaration + "\n\tInteractedEntityID int64").replace(
        writer, writer + "\n\tr.Varint64(&e.InteractedEntityID)")


def correction_649_reader(source: str) -> str:
    # Stock BDS 1.20.62.03 ends #161 with the prediction type, matching
    # Cloudburst v649. The original Go codec stops after the tick.
    declaration = "type CorrectPlayerMovePrediction struct {"
    last = "io.Varuint64(&pk.Tick)"
    if source.count(declaration) != 1 or source.count(last) != 1 or "PredictionType" in source:
        raise ValueError("unrecognized 649 movement correction codec")
    return source.replace(declaration, declaration + "\n\tPredictionType byte").replace(
        last, last + "\n\tio.Uint8(&pk.PredictionType)")


def legacy_batch_reader(source: str, position: str) -> str:
    # #172 uses the old BlockPos encoding for both the origin and each
    # primary/secondary change. The centres of #174 and #175 remain signed.
    if position == "origin":
        old = "io.SubChunkPos(&pk.Position)"
        correct = "io.UBlockPos((*protocol.BlockPos)(&pk.Position))"
        declaration = "func (pk *UpdateSubChunkBlocks) Marshal("
    elif position == "entry":
        old = "r.BlockPos(&x.BlockPos)"
        correct = "r.UBlockPos(&x.BlockPos)"
        declaration = "func (x *BlockChangeEntry) Marshal("
    else:
        raise ValueError("unknown batch coordinate")
    head, marker, body = source.partition(declaration)
    method, end, tail = body.partition("\n}")
    if not marker or not end or method.count(old) + method.count(correct) != 1:
        raise ValueError("unexpected legacy batch coordinate codec")
    return head + marker + method.replace(old, correct) + end + tail


def offline_819(module: Path, output: Path, version: int, mapping: dict):
    """Use 819's certificate envelope for self-signed loopback probes only."""
    directory = subprocess.check_output(
        ["go", "list", "-m", "-f", "{{.Dir}}", "github.com/sandertv/gophertunnel"],
        cwd=module, text=True, env=dict(os.environ, GOTOOLCHAIN="local", GOPROXY="off")).strip()
    # Go matches overlay keys before resolving module-cache junctions.
    root = Path(directory) / "minecraft"
    if not root.is_absolute() or not root.is_dir():
        raise ValueError("invalid module path for offline 819 probe")

    def change(path, marker, before, after):
        source = Path(mapping.get(str(path), path)).read_text(encoding="utf-8")
        prefix, boundary, implementation = source.partition(marker)
        if not boundary or implementation.count(before) != 1:
            raise ValueError(f"unexpected offline probe writer in {path.name}")
        patched = output.with_suffix("." + path.name)
        patched.write_text(prefix + boundary + implementation.replace(before, after), encoding="utf-8", newline="\n")
        mapping[str(path)] = str(patched)

    request = root / "protocol/login/request.go"
    dialer = root / "dial.go"
    if version <= 800:
        change(request, "func EncodeOffline(", "return encodeRequest(request)", """
        chain, _ := json.Marshal(request)
        envelope, _ := json.Marshal(struct { Certificate string; AuthenticationType int; Token string }{
            Certificate:string(chain), AuthenticationType:2,
        })
        buf := bytes.NewBuffer(nil)
        _ = binary.Write(buf, binary.LittleEndian, int32(len(envelope)))
        buf.Write(envelope)
        _ = binary.Write(buf, binary.LittleEndian, int32(len(request.RawToken)))
        buf.WriteString(request.RawToken)
        return buf.Bytes()""")
    elif 827 <= version <= 860:
        change(dialer, "func ", "request = login.EncodeWave1ProbeOffline(conn.identityData, conn.clientData, key)",
               "request = login.EncodeOffline(conn.identityData, conn.clientData, key, false)")
    elif version in (898, 924):
        change(dialer, "func ", "request = login.EncodeOffline(conn.identityData, conn.clientData, key, token, d.EnableLegacyAuth)",
               'request = login.EncodeOffline(conn.identityData, conn.clientData, key, "", false)')
    elif version >= 944:
        change(dialer, "func ", "request = login.EncodeOffline(conn.identityData, conn.clientData, key, d.EnableLegacyAuth)",
               "request = login.EncodeOffline(conn.identityData, conn.clientData, key, true)")
        change(request, "func EncodeOffline(", "req.Legacy = true", "req.Legacy = false")


def build(module: Path, version: int, output: Path, cache: Path | None = None,
          transport: Transport = Transport.RAKNET, *, host_protocol: int | None = None) -> None:
    module = module.resolve(strict=True)
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    prepared = output.with_suffix(".go")
    probe = render(version, module, transport, host_protocol=host_protocol)
    formatted = subprocess.run(["gofmt"], input=probe, text=True, capture_output=True)
    if formatted.returncode:
        raise ValueError(formatted.stderr)
    prepared.write_text(formatted.stdout, encoding="utf-8", newline="\n")
    sources = [module / "go.mod", module / "go.sum", module / "version.go", prepared]
    overlay = module / "overlay.json"
    mapping = json.loads(overlay.read_bytes())["Replace"] if overlay.is_file() else {}
    if version <= 844:
        replacement = re.search(r'=> "?([^"\n]*gophertunnel)"?\s*$', (module / "go.mod").read_text(), re.MULTILINE)
        if not replacement:
            raise ValueError("probe needs the prepared local gophertunnel checkout")
        protocol = (module / replacement[1] / "minecraft/protocol").resolve(strict=True)
        for field, filename in (("origin", "packet/update_sub_chunk_blocks.go"), ("entry", "block.go")):
            original = protocol / filename
            source = Path(mapping.get(str(original), original)).read_text(encoding="utf-8")
            corrected = legacy_batch_reader(source, field)
            if corrected != source:
                patched = output.with_suffix(f".batch-{field}.go")
                patched.write_text(corrected, encoding="utf-8", newline="\n")
                mapping[str(original)] = str(patched)
    if version == 649:
        correction = protocol / "packet/correct_player_move_prediction.go"
        patched = output.with_suffix(".correction.go")
        patched.write_text(correction_649_reader(correction.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
        mapping[str(correction)] = str(patched)
    if host_protocol == 819:
        offline_819(module, output, version, mapping)
    if version == 818 and host_protocol == 819:
        # v1.47.0 leaves the offline authentication type at zero. 819
        # requires the explicit offline marker used by its native writer.
        request = protocol / "login/request.go"
        source = request.read_text(encoding="utf-8")
        offline = "request := &request{Certificate: certificate{Chain: chain{firstJWT}}}"
        if source.count(offline) != 1 or offline not in source.partition("func EncodeOffline(")[2]:
            raise ValueError("unexpected 818 offline login writer")
        patched = output.with_suffix(".offline.go")
        patched.write_text(source.replace(offline, offline + "\n\trequest.AuthenticationType = 2"),
                           encoding="utf-8", newline="\n")
        mapping[str(request)] = str(patched)
    if 671 <= version <= 712:
        events = protocol / "events.go"
        patched = output.with_suffix(".events.go")
        patched.write_text(event_reader(events.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
        mapping[str(events)] = str(patched)
    sources.extend(Path(p) for p in mapping.values())
    mapping[str(module / "main.go")] = str(prepared)
    config = output.with_suffix(".json")
    config.write_text(json.dumps({"Replace": mapping}), encoding="utf-8")
    env = dict(os.environ, GOMAXPROCS="1", GOTOOLCHAIN="local", GOPROXY="off", GOMEMLIMIT="192MiB")
    if cache:
        env["GOCACHE"] = str(cache.resolve())
    subprocess.run(["go", "build", "-mod=readonly", "-p", "1", "-trimpath",
                    "-overlay=" + str(config), "-o", str(output), "."], check=True, cwd=module, env=env)
    provenance = {p.name: sha256(p.read_bytes()).hexdigest() for p in sources + [output]}
    output.with_suffix(".sha256.json").write_text(json.dumps(provenance, sort_keys=True, indent=2) + "\n")
    print(version, provenance[output.name], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", choices=PROBE_CLIENTS, type=int)
    parser.add_argument("module", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cache", type=Path)
    parser.add_argument("--host-protocol", choices=[819], type=int, help="target-specific offline login writer")
    parser.add_argument("--transport", choices=["raknet", "nethernet"], default=Transport.RAKNET.value)
    args = parser.parse_args()
    build(args.module, args.version, args.output, args.cache, Transport(args.transport), host_protocol=args.host_protocol)
