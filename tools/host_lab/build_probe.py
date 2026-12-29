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


class Transport(Enum):
    RAKNET = "raknet"
    NETHERNET = "nethernet"
    DUAL = "dual"  # BDS topology only, each client always selects one wire transport.


def render(version: int, module: Path, transport: Transport = Transport.RAKNET) -> str:
    if transport == Transport.DUAL:
        raise ValueError("a probe requires exactly one transport")
    if version not in CLIENTS:
        raise ValueError("unknown protocol")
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
        if "login." + name in (module / "main.go").read_text(encoding="utf-8"):
            envelope = f'login.{name} = mode != "stock"'
    source = source.replace("PROBE_PROTOCOL", str(version)).replace("PROBE_ENVELOPE", envelope)
    device = f"{0x4D530000 + version:032x}" if version >= 924 else f"b561e36a-4547-49f1-af4d-{version:012d}"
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
    if version <= 686:
        source = source.replace("s.Container.ContainerID", "s.ContainerID")
        source = source.replace(", NumberOfCrafts:1", "")
    if version <= 712:
        source = source.replace("ci.Container.ContainerID", "ci.ContainerID")
    if version >= 2168:
        source = source.replace("range v.Recipes", "range v.ShapedRecipes").replace("len(v.Recipes)", "len(v.ShapedRecipes)")
        source = source.replace("if r,ok:=entry.(*protocol.ShapedRecipe);ok && r.RecipeID", "if entry.RecipeID")
        source = source.replace("gold=r.RecipeNetworkID", "gold=entry.RecipeNetworkID")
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


def build(module: Path, version: int, output: Path, cache: Path | None = None,
          transport: Transport = Transport.RAKNET) -> None:
    module = module.resolve(strict=True)
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    prepared = output.with_suffix(".go")
    formatted = subprocess.run(["gofmt"], input=render(version, module, transport), text=True, capture_output=True)
    if formatted.returncode:
        raise ValueError(formatted.stderr)
    prepared.write_text(formatted.stdout, encoding="utf-8", newline="\n")
    sources = [module / "go.mod", module / "go.sum", module / "version.go", prepared]
    overlay = module / "overlay.json"
    mapping = json.loads(overlay.read_bytes())["Replace"] if overlay.is_file() else {}
    if version <= 712:
        replacement = re.search(r"=> (.*gophertunnel)\s*$", (module / "go.mod").read_text(), re.MULTILINE)
        if not replacement:
            raise ValueError("early probes need the prepared local gophertunnel checkout")
        events = (module / replacement[1] / "minecraft/protocol/events.go").resolve(strict=True)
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
    parser.add_argument("version", choices=CLIENTS, type=int)
    parser.add_argument("module", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cache", type=Path)
    parser.add_argument("--transport", choices=["raknet", "nethernet"], default=Transport.RAKNET.value)
    args = parser.parse_args()
    build(args.module, args.version, args.output, args.cache, Transport(args.transport))
