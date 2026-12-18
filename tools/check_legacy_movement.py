"""Compare movement in both directions with independent Go packet writers. No network."""
import argparse
import os
from pathlib import Path
import shutil
from string import Template
import subprocess
import tempfile

from protocol_codegen.compare_121_packets import GO_TAGS

ROOT = Path(__file__).resolve().parents[1]
CODEGEN = ROOT / "tools/protocol_codegen"


def fixture(version):
    template = Template((CODEGEN / "testdata/movement.go.in").read_text(encoding="utf-8"))
    angles = """
        input.InteractPitch, input.InteractYaw = input.Pitch, input.Yaw
        if target >= 748 {
            input.InteractPitch, input.InteractYaw = 7, 9
            input.CameraOrientation = [3]float32{0, 0, 1}
        }"""
    raw = """
        input.RawMoveVector = input.MoveVector
        if target >= 766 { input.RawMoveVector = [2]float32{1, -1} }"""
    flags = """
        set(packet.InputFlagUp)
        set(packet.InputFlagStartJumping)
        if scenario&1 != 0 { set(packet.InputFlagPerformBlockActions) }
        set(packet.InputFlagHandledTeleport)
        if scenario&2 != 0 { set(packet.InputFlagClientPredictedVehicle) }"""
    for introduced, flag in [(729, "VerticalCollision"), (748, "CameraRelativeMovementEnabled"),
                             (748, "StopSpinAttack"), (766, "SneakCurrentRaw")]:
        if version >= introduced:
            flags += f"\n if target >= {introduced} {{ set(packet.InputFlag{flag}) }}"
    if version == 2259:
        flags += """
            if scenario&1 != 0 { set(packet.InputFlagSwapOffhand) }
            if scenario&2 != 0 { input.InputMode = packet.InputModeGamePadAndMouse }"""
    elif version == 2225:
        flags += "\n if target == 2259 && scenario&2 != 0 { input.InputMode = packet.InputModeGamePad }"
    # Native lists retain insertion order. Converting from a bitset emits ascending IDs.
    flags = "if scenario < 4 || scenario == 9 {" + flags + """
        } else {
            if scenario != 6 { set(packet.InputFlagSneaking) }
            switch scenario {
            case 4:
                set(packet.InputFlagSneakDown)
                set(packet.InputFlagStartSneaking)
            case 5:
                set(packet.InputFlagSneakDown)
            case 6:
                set(packet.InputFlagStopSneaking)
            case 7:
                set(packet.InputFlagSneakToggleDown)
                set(packet.InputFlagPersistSneak)
            case 8, 10:
                set(packet.InputFlagSneakDown)
                set(packet.InputFlagPerformItemInteraction)
            }
        }"""
    if version >= 766:
        flags += """
        if target >= 766 {
            if scenario == 4 { set(packet.InputFlagSneakPressedRaw) }
            if scenario == 4 || scenario == 5 || scenario == 8 || scenario == 10 { set(packet.InputFlagSneakCurrentRaw) }
            if scenario == 6 { set(packet.InputFlagSneakReleasedRaw) }
        }"""
    interaction = ""
    if version >= 712:
        interaction += "if target >= 712 { use.TriggerType, use.ClientPrediction = 2, 1 }\n"
    if version >= 944:
        interaction += "if target >= 944 { use.ClientCooldownState = 1 }\n"
    if version >= 975:
        interaction += "use.HeldItem.Stack.BlockingTick = blockingTick\n"
    if version >= 2193:
        interaction += "if target == 2193 || target == 2259 { use.Hand = protocol.HandSlotOffHand }\n"
    if version in (2225, 2259):
        mode = "InputModeGamePadAndMouse" if version == 2259 else "InputModeGamePad"
        interaction += f"if target == 2259 {{ input.InputMode = packet.{mode} }}\n"
    if version >= 2168:
        return template.substitute(
            delta="""if mask&1 != 0 { delta.PositionX = protocol.Option(float32(17.25)) }
                     if mask&2 != 0 { delta.PositionY = protocol.Option(float32(-61)) }
                     if mask&4 != 0 { delta.PositionZ = protocol.Option(float32(-260.5)) }
                     if mask&8 != 0 { delta.RotationX = protocol.Option(float32(45)) }
                     if mask&16 != 0 { delta.RotationY = protocol.Option(float32(90)) }
                     if mask&32 != 0 { delta.RotationYHead = protocol.Option(float32(135)) }
                     delta.OnGround = mask&64 != 0
                     delta.ForceMove = mask&128 != 0
                     delta.ForceMoveLocalEntity = mask&256 != 0
                     delta.ForceCompletion = mask&512 != 0""" +
                  ("" if version == 2168 else "\n delta.Ticks = 300"),
            angles=angles, raw=raw, interaction=interaction + "input.ItemInteractionData = protocol.Option(use)",
            item_writer="ItemInstance",
            hands=("if target == 2259 { entity.Hand, release.Hand = protocol.HandSlotOffHand, protocol.HandSlotOffHand }"
                   if version >= 2225 else ""),
            flags="""input.InputData = protocol.NewInputFlags(packet.InputFlagCount)
                     set := input.InputData.Set
                     """ + flags,
            blocks="input.BlockActions = protocol.Option(actions)",
            vehicle="""rotation := input.MoveVector
                       rotation[0], rotation[1] = 37, -55
                       input.VehicleRotation = protocol.Option(rotation)
                       input.ClientPredictedVehicle = protocol.Option(int64(-321))""",
            teleport="""move.TeleportData = protocol.Option(protocol.TeleportData{
                        TeleportCause: 3, TeleportSourceEntityType: 32})""")
    initializer = ("set := func(mask uint64) { input.InputData |= mask }" if version < 766 else
                   """input.InputData = protocol.NewBitset(packet.PlayerAuthInputBitsetSize)
                      set := input.InputData.Set""")
    return template.substitute(
        delta="""delta.Flags = mask & 511
                 delta.Position = [3]float32{17.25, -61, -260.5}
                 delta.Rotation = [3]float32{45, 90, 135}""",
        angles=angles if version >= 748 else "", raw=raw if version >= 766 else "",
        interaction=interaction + "input.ItemInteractionData = use",
        item_writer="ItemInstanceNew" if version == 1001 else "ItemInstance",
        flags=initializer + "\n" + flags, blocks="input.BlockActions = actions",
        hands="",
        vehicle="input.VehicleRotation, input.ClientPredictedVehicle = [2]float32{37,-55}, -321",
        teleport="move.TeleportCause, move.TeleportSourceEntityType = 3, 32")


def check(clients, modules, mod2193, registry):
    targets = [2168, 2193, 2259, *GO_TAGS, 944, 975, 1001]
    env = dict(os.environ, GOPROXY="off", GOWORK="off", GOTOOLCHAIN="local")
    with tempfile.TemporaryDirectory(prefix="ms-move-") as temp:
        work = Path(temp)
        exe = work / "movement.exe"
        subprocess.run(["clang++", "-std=c++20", "-Isrc", "-fconstexpr-steps=20000000",
                        CODEGEN / "CheckLegacyMovement.cpp",
                        ROOT / "src/MagicStar/PacketAdapters/Preview/PreviewBackendProjection.cpp",
                        "-o", exe], cwd=ROOT, check=True)
        shutil.copyfile(registry, work / "registry.bin")
        for version in [2225, *targets]:
            if version < 898:
                mod = clients / f"p{version}/probe.mod"
            elif version == 2193:
                mod = mod2193
            else:
                mod = modules / ("native2225.mod" if version == 2225 else f"p{version}.mod")
            shutil.copyfile(mod, work / "go.mod")
            shutil.copyfile(mod.with_suffix(".sum"), work / "go.sum")
            (work / "main.go").write_text(fixture(version), encoding="utf-8")
            expected = targets if version == 2225 else [version]
            shield = subprocess.check_output([exe, "--shield-id", str(version)], cwd=work, text=True).strip()
            subprocess.run(["go", "run", "-mod=readonly", "main.go", str(version), shield, *map(str, expected)],
                           cwd=work, env=env, check=True)
            if version != 2225:
                subprocess.run([exe, str(version)], cwd=work, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("clients", type=Path, help="build_121_lab_client.py output for 685 through 860")
    parser.add_argument("modules", type=Path, help="native2225.mod and p898 through p2259 .mod/.sum files")
    parser.add_argument("mod2193", type=Path, help="module for protocol 2193 with a matching .sum")
    parser.add_argument("registry", type=Path, help="native 2225 ItemRegistry for item bindings and shield IDs")
    args = parser.parse_args()
    check(args.clients.resolve(), args.modules.resolve(), args.mod2193.resolve(), args.registry.resolve())
