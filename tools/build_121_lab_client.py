"""Build local 1.21 wire probes with the 898 online dialler. Never run a client."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess

from protocol_codegen.compare_121_packets import GO_TAGS

MODULE = "github.com/sandertv/gophertunnel"
TRANSPORT = {"compression.go", "decoder.go", "encoder.go", "encryption.go",
             "login.go", "client_to_server_handshake.go", "server_to_client_handshake.go"}


def replace_once(code, old, new):
    if code.count(old) != 1:
        raise ValueError(f"unexpected lab source at {old!r}")
    return code.replace(old, new)


def adapt_connection(code, protocol):
    if protocol < 776:
        # StartGame already includes all items. Continue with the existing shield
        # lookup and radius request without waiting for a second registry.
        code = replace_once(code, "\tcase *packet.ItemRegistry:\n\t\treturn conn.handleItemRegistry(pk)\n", "")
        code = replace_once(code, "\t})\n\t_ = conn.WritePacket(&packet.ItemRegistry{Items: data.Items})",
                            "\t\tItems: data.Items,\n\t})")
        start = code.index("\tconn.expect(packet.IDItemRegistry)")
        end = code.index("\tconn.gameData.Items = pk.Items", start)
        if "func (conn *Conn) handleItemRegistry(" not in code[start:end] or end - start > 512:
            raise ValueError("unexpected 898 item registry handler")
        code = code[:start] + code[end:]
    if protocol < 766:
        code = replace_once(code, "UUID:        pack.UUID(),", "UUID:        pack.UUID().String(),")
        code = replace_once(code, "id := pack.UUID.String()", "id := pack.UUID")
    if protocol < 748:
        code = replace_once(code, "\t\t\tDownloadURL: pack.DownloadURL(),\n", "")
    # Only the lab copy changes. DoSpawn must not wake the consumer while
    # initialization and the version-specific loading acknowledgement are queued.
    ready = ("&packet.Respawn{State: packet.RespawnStateClientReadyToSpawn, "
             "Position: conn.gameData.PlayerPosition, EntityRuntimeID: runtime}" if protocol <= 686 else
             "&packet.ServerBoundLoadingScreen{Type: packet.LoadingScreenTypeEnd}")
    return replace_once(code, """\t\tclose(conn.spawn)
\t\tconn.loggedIn = true
\t\t_ = conn.WritePacket(&packet.SetLocalPlayerAsInitialised{EntityRuntimeID: conn.gameData.EntityRuntimeID})""",
                        """\t\truntime := conn.gameData.EntityRuntimeID
\t\tif runtime == 0 {
\t\t\treturn
\t\t}
\t\tif err := conn.WritePacket(&packet.SetLocalPlayerAsInitialised{EntityRuntimeID: runtime}); err != nil {
\t\t\treturn
\t\t}
\t\tif err := conn.WritePacket(""" + ready + """); err != nil {
\t\t\treturn
\t\t}
\t\tconn.loggedIn = true
\t\tclose(conn.spawn)""")


def adapt_armor_damage(wire, protocol):
    # See docs/managed-raknet-lab.md for the version-pinned independent layouts.
    # Only the disposable gameplay codec is changed, never the module cache.
    if protocol not in (712, 729, 748, 844):
        return
    source = wire / "packet/player_armour_damage.go"
    if protocol == 844:
        code = replace_once(source.read_text(), "protocol.SliceVarint32Length(io, &pk.List)",
                            "protocol.Slice(io, &pk.List)")
    else:
        code = replace_once(source.read_text(), "PlayerArmourDamageFlagHelmet = 1 << (iota + 1)",
                            "PlayerArmourDamageFlagHelmet = 1 << iota")
    source.write_text(code, newline="\n")


def adapt_inventory_options(wire, protocol):
    # Mojang and Cloudburst already use signed VarInts before 827. Correct
    # the four legacy fields in the disposable probe only, preserving the bool.
    if protocol > 819:
        return
    source = wire / "packet/set_player_inventory_options.go"
    code = source.read_text()
    for field in ("LeftInventoryTab", "RightInventoryTab", "InventoryLayout", "CraftingLayout"):
        code = replace_once(code, f"{field} byte", f"{field} int32")
        code = replace_once(code, f"io.Uint8(&pk.{field})", f"io.Varint32(&pk.{field})")
    source.write_text(code, newline="\n")


def adapt_block_positions_and_radius(wire, protocol):
    # Mojang r/21 specifies a byte radius cap and NetworkBlockPosition for
    # bulk block updates and packed item use. Dig actions retain BlockPos.
    if protocol > 844:
        return
    radius = wire / "packet/request_chunk_radius.go"
    code = replace_once(radius.read_text(), "MaxChunkRadius int32", "MaxChunkRadius uint8")
    code = replace_once(code, "io.Varint32(&pk.MaxChunkRadius)", "io.Uint8(&pk.MaxChunkRadius)")
    radius.write_text(code, newline="\n")
    updates = wire / "packet/update_sub_chunk_blocks.go"
    code = replace_once(updates.read_text(), "Position protocol.SubChunkPos", "Position protocol.BlockPos")
    code = replace_once(code, "io.SubChunkPos(&pk.Position)", "io.UBlockPos(&pk.Position)")
    updates.write_text(code, newline="\n")
    for filename, receiver in (("writer.go", "w"), ("reader.go", "r")):
        source = wire / filename
        code = replace_once(source.read_text(), f"{receiver}.BlockPos(&x.BlockPosition)",
                            f"{receiver}.UBlockPos(&x.BlockPosition)")
        if protocol <= 686:
            # SoundPos scales coordinates by eight before encoding the network position.
            code = replace_once(code, f"{receiver}.BlockPos(&b)", f"{receiver}.UBlockPos(&b)")
        source.write_text(code, newline="\n")
    if protocol <= 686:
        block = wire / "block.go"
        code = replace_once(block.read_text(), "r.BlockPos(&x.BlockPos)", "r.UBlockPos(&x.BlockPos)")
        block.write_text(code, newline="\n")


def check_registry(player, local_mod, module, protocol):
    template = Path(__file__).parent / "protocol_codegen/testdata/lab_registry_test.go.in"
    test = template.read_text()
    if protocol < 776:
        test = replace_once(test, "// REGISTRY_SETUP", "start.Items = items")
    else:
        test = replace_once(test, "// REGISTRY_DELIVERY", """
    if len(c.bufferedSend) != 0 || !reflect.DeepEqual(c.expectedIDs.Load(), []uint32{packet.IDItemRegistry}) {
        t.Fatal("expected a separate registry before requesting chunks")
    }
    if err := c.handleItemRegistry(&packet.ItemRegistry{Items: items}); err != nil {
        t.Fatal(err)
    }""")
    (module / "minecraft/lab_registry_test.go").write_text(test)
    subprocess.run(["go", "test", "-count=1", "-mod=readonly", f"-modfile={local_mod}", "-run", "^TestLab",
                    f"{MODULE}/minecraft"], cwd=player, check=True)


def build(player, modfile, cache, output, protocol):
    modern = cache / f"gophertunnel@{GO_TAGS[898]}"
    legacy = cache / f"gophertunnel@{GO_TAGS[protocol]}" / "minecraft/protocol"
    if not re.search(rf"\bCurrentProtocol\s*=\s*{protocol}\b", (legacy / "info.go").read_text()):
        raise ValueError(f"wrong codec for {protocol}")
    work = output / f"p{protocol}"
    work.mkdir(parents=True, exist_ok=False)
    module = work / "gophertunnel"
    wire = module / "minecraft/protocol"
    for source in (modern / "minecraft").rglob("*"):
        if not source.is_file() or source.name.endswith("_test.go"):
            continue
        dest = module / source.relative_to(modern)
        if dest.parent == wire or (dest.parent == wire / "packet" and dest.name not in TRANSPORT):
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, dest)
    for name in ("go.mod", "go.sum", "LICENSE"):
        shutil.copyfile(modern / name, module / name)
    for folder in (legacy, legacy / "packet"):
        for source in folder.glob("*.go"):
            if source.name.endswith("_test.go") or (folder != legacy and source.name in TRANSPORT):
                continue
            shutil.copyfile(source, wire / source.relative_to(legacy))
    adapt_armor_damage(wire, protocol)
    adapt_inventory_options(wire, protocol)
    adapt_block_positions_and_radius(wire, protocol)
    conn = module / "minecraft/conn.go"
    conn.write_text(adapt_connection(conn.read_text(), protocol), newline="\n")
    for folder in ("auth", "protocol/login", "protocol/packet"):
        for source in (modern / "minecraft" / folder).glob("*.go"):
            if source.name.endswith("_test.go") or (folder == "protocol/packet" and source.name not in TRANSPORT):
                continue
            if source.read_bytes() != (module / source.relative_to(modern)).read_bytes():
                raise ValueError(f"changed online code in {source.name}")
    local_mod = work / "probe.mod"
    shutil.copyfile(modfile, local_mod)
    shutil.copyfile(modfile.with_suffix(".sum"), local_mod.with_suffix(".sum"))
    subprocess.run(["go", "mod", "edit", f"-modfile={local_mod}", f"-replace={MODULE}={module.as_posix()}"],
                   cwd=player, check=True)
    check_registry(player, local_mod, module, protocol)
    subprocess.run(["go", "build", "-mod=readonly", "-tags=legacyprotocol", f"-modfile={local_mod}",
                    "-o", work / "probe.exe", "."], cwd=player, check=True)
    print(f"p{protocol} built with {GO_TAGS[898]} online code and {GO_TAGS[protocol]} gameplay", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("player", type=Path, help="local Go lab client source directory")
    parser.add_argument("modfile", type=Path, help="898 player .mod with matching .sum")
    parser.add_argument("output", type=Path, help="new per-protocol directories will be created here")
    parser.add_argument("protocol", type=int, nargs="+", choices=[p for p in GO_TAGS if p <= 898])
    args = parser.parse_args()
    cache = Path(subprocess.check_output(["go", "env", "GOMODCACHE"], text=True).strip()) / "github.com/sandertv"
    for protocol in args.protocol:
        build(args.player.resolve(), args.modfile.resolve(), cache, args.output.resolve(), protocol)
