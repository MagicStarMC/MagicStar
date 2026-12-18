#!/usr/bin/env python3
"""Offline SDK packet inventory and declared MagicStar routing audit.

Only Python's standard library is needed. SDKs and product sources are read-only.
Token equality is a review candidate, never runtime admission evidence.
"""

from __future__ import annotations

import argparse
import ast
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import re
import sys


SDK_BASE = Path.home() / "go/pkg/mod/github.com/sandertv"
# The exact pinned timestamp is intentionally visible in --help and source pins.
SOURCE_SDK = SDK_BASE / "gophertunnel@v1.63.1-0.20261110114853-312cf3a12c0e"
TARGET_SDK = SDK_BASE / "gophertunnel@v1.57.2-0.20260805192436-b36ddade9b46"
# SHA-256 over sorted JSON filenames, NUL, and the SHA-256 bytes of each
# LF-normalized file. Ties unpacked archives and Git checkouts to the same pin.
MOJANG_PINS = {
    2168: ("80f5254176d199507f83a22495cb54eeb4352cd5", "2280f4860f0ff367fbb1c3509b63f2665274b3c80412417dfed1967e6551a616"),
    2225: ("0879ab5c4c70be1bd520e32a8c49ea4a155616d6", "fc655aafb9df2ccaf3c52b12edaaf59c69178df84e9cfec11d028ac82328fa65"),
}
CLOUDBURST_COMMIT = "7163a6aedaefbc1d188431ef90ebc703b1138340"
CLOUDBURST_TSV_SHA256 = "867eab070200200f68d3e53e1585d3a9d724556e3a134f28ca7f35e97f62ed1a"
RECIPIENT_DIRECTIONS = {"SERVER": ["C2S"], "CLIENT": ["S2C"], "BOTH": ["C2S", "S2C"]}
FAMILIES = {
    "bootstrap/control": "Login PlayStatus ServerToClientHandshake ClientToServerHandshake Disconnect SetTime StartGame SetHealth SetSpawnPosition Respawn SetDifficulty SetPlayerGameType SetDefaultGameType RequestNetworkSettings NetworkSettings NetworkStackLatency SetLocalPlayerAsInitialised ServerBoundLoadingScreen GameRulesChanged SyncWorldClocks UpdateAdventureSettings AdventureSettings UpdateAbilities RequestAbility RequestPermissions ClientCheatAbility UpdatePlayerGameType SetCommandsEnabled",
    "terrain/block": "LevelChunk SubChunk SubChunkRequest UpdateBlock UpdateBlockSynced UpdateSubChunkBlocks BlockActorData BlockEvent ChangeDimension DimensionData RequestChunkRadius ChunkRadiusUpdated NetworkChunkPublisherUpdate BiomeDefinitionList VoxelShapes JigsawStructureData CurrentStructureFeature StructureBlockUpdate StructureTemplateDataRequest StructureTemplateDataResponse OpenSign TickingAreasLoadStatus",
    "actors/entity": "AddPlayer AddActor RemoveActor AddItemActor TakeItemActor AddPainting SetActorData SetActorMotion SetActorLink UpdateAttributes PlayerList PlayerSkin AvailableActorIdentifiers SyncActorProperty SpawnExperienceOrb MobEffect HurtArmour PlayerArmourDamage Animate AnimateEntity AddVolumeEntity RemoveVolumeEntity ChangeMobProperty DeathInfo SetPassengerOfBlock ClientBoundAttributeLayerSync",
    "inventory/items/crafting": "InventoryTransaction MobEquipment MobArmourEquipment InventoryContent InventorySlot ContainerOpen ContainerClose ContainerSetData CraftingData CreativeContent ItemRegistry ItemStackRequest ItemStackResponse PlayerHotBar PlayerEnchantOptions ContainerRegistryCleanup SetPlayerInventoryOptions SetPlayerFurnaceOptions PlayerToggleCrafterSlotRequest UnlockedRecipes TrimData UpdateTrade UpdateEquip GUIDataPickItem BookEdit CompletedUsingItem ClientStartItemCooldown ServerboundStonecutterSetRecipe ClientboundStonecutterSetRecipe ServerboundCursorItemDrag",
    "movement/interaction": "MovePlayer MoveActorAbsolute MoveActorDelta ServerPlayerPostMovePosition PlayerAuthInput PlayerAction Interact BlockPickRequest ActorPickRequest CorrectPlayerMovePrediction MotionPredictionHints MovementEffect ClientMovementPredictionSync UpdateClientInputLocks ClientCameraAimAssist CameraAimAssist CameraAimAssistPresets CameraAimAssistActorPriority PlayerLocation LocatorBar",
    "sounds/events": "LevelEvent LevelEventGeneric LevelSoundEvent PlaySound StopSound ActorEvent SimpleEvent Event SpawnParticleEffect ClientboundUpdateSoundData RecordStarted ClientboundPlayAudioContent ServerboundRegisterAudioContent Emote EmoteList",
    "chat/commands": "Text AvailableCommands CommandRequest CommandOutput CommandBlockUpdate UpdateSoftEnum SettingsCommand FilterText NPCRequest NPCDialogue ScriptMessage ScriptCustomEvent",
    "cache/resources": "ResourcePacksInfo ResourcePackStack ResourcePackClientResponse ResourcePackDataInfo ResourcePackChunkData ResourcePackChunkRequest ResourcePacksReadyForValidation ClientCacheStatus ClientCacheBlobStatus ClientCacheMissResponse FeatureRegistry EducationResourceURI",
    "UI/optional": "SetTitle ModalFormRequest ModalFormResponse ServerSettingsRequest ServerSettingsResponse ShowProfile ShowCredits BossEvent Camera CameraShake CameraPresets CameraInstruction CameraSpline SetHud ClientBoundCloseForm ClientBoundDataDrivenUIShowScreen ClientBoundDataDrivenUICloseScreen ClientBoundDataDrivenUIReload ServerBoundDataDrivenScreenClosed ClientBoundTextureShift ClientBoundControlSchemeSet PlayerFog ToastRequest OnScreenTextureAnimation ClientBoundMapItemData MapInfoRequest MapCreateLockedCopy RemoveObjective SetDisplayObjective SetScore SetScoreboardIdentity ClientBoundDebugRenderer DebugInfo GraphicsOverrideParameter PrimitiveShapes",
}
FAMILY_BY_NAME = {name: family for family, names in FAMILIES.items() for name in names.split()}
CPP_ALIASES = {
    "PlayerEquipment": "MobEquipment", "MobArmorEquipment": "MobArmourEquipment",
    "FullChunkData": "LevelChunk", "SubChunkPacket": "SubChunk",
    "MoveDeltaActor": "MoveActorDelta", "DimensionDataPacket": "DimensionData",
    "UpdateAbilitiesPacket": "UpdateAbilities", "ItemRegistryPacket": "ItemRegistry",
    "ClientCacheMissResponsePacket": "ClientCacheMissResponse",
    "MapData": "ClientBoundMapItemData", "LegacyTelemetryEvent": "Event",
    "ClientboundAttributeLayerSyncPacket": "ClientBoundAttributeLayerSync",
    "PrimitiveShapesPacket": "PrimitiveShapes",
}


def sha(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def tokens(text: str, newlines: bool = False) -> list[str]:
    """Lex comments separately from literals; retain token boundaries and literals.

    This is a lexical comparison, not Go type checking or AST equivalence.
    Newlines are available to the constant parser; Marshal comparison ignores
    them as whitespace. Explicit semicolons remain tokens (conservative).
    """
    pattern = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|`[^`]*`|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|\r?\n|[^\S\r\n]+|[A-Za-z_][A-Za-z_0-9]*|(?:0[xX][0-9a-fA-F_]+|[0-9][A-Za-z_0-9.]*)|<<|>>|::|:=|==|!=|<=|>=|&&|\|\||&\^|\.\.\.|[^\s]')
    result = []
    for match in pattern.finditer(text):
        token = match.group()
        if token.startswith(("//", "/*")):
            if "\n" in token and result and newlines:
                result.append("\n")
            continue
        if token.isspace():
            if "\n" in token and result:
                previous = result[-1]
                if newlines or re.fullmatch(r'[A-Za-z_0-9]+|[)}\]]|".*"|\'.*\'|`[\s\S]*`', previous):
                    if previous != "\n":
                        result.append("\n")
            continue
        result.append(token)
    return result


def close_index(items: list[str], start: int) -> int:
    opening = items[start]
    closing = {"(": ")", "{": "}", "[": "]"}[opening]
    depth = 0
    for index in range(start, len(items)):
        if items[index] == opening:
            depth += 1
        elif items[index] == closing:
            depth -= 1
            if depth == 0:
                return index
    raise ValueError(f"unclosed {opening}")


def integer_expression(expression: list[str], constants: dict[str, int], iota: int) -> int:
    expression = [str(iota if token == "iota" else constants[token]) if token == "iota" or token in constants else token for token in expression if token != "\n"]
    tree = ast.parse(" ".join(expression), mode="eval")
    binary = {ast.Add: lambda a, b: a + b, ast.Sub: lambda a, b: a - b,
              ast.Mult: lambda a, b: a * b, ast.LShift: lambda a, b: a << b,
              ast.RShift: lambda a, b: a >> b, ast.BitOr: lambda a, b: a | b,
              ast.BitAnd: lambda a, b: a & b, ast.BitXor: lambda a, b: a ^ b}

    def evaluate(node):
        if isinstance(node, ast.Expression):
            return evaluate(node.body)
        if isinstance(node, ast.Constant) and type(node.value) is int:
            return node.value
        if isinstance(node, ast.BinOp) and type(node.op) in binary:
            return binary[type(node.op)](evaluate(node.left), evaluate(node.right))
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub, ast.Invert)):
            value = evaluate(node.operand)
            return value if isinstance(node.op, ast.UAdd) else -value if isinstance(node.op, ast.USub) else ~value
        raise ValueError(f"unsupported constant expression: {expression}")
    return evaluate(tree)


def parse_constants(text: str) -> dict[str, int]:
    items = tokens(text, newlines=True)
    constants = {}
    index = 0
    while index < len(items):
        if items[index] != "const":
            index += 1
            continue
        index += 1
        grouped = items[index] == "("
        end = close_index(items, index) if grouped else next((i for i in range(index, len(items)) if items[i] == "\n"), len(items))
        block = items[index + 1:end] if grouped else items[index:end]
        statements = []
        current = []
        for token in block + ["\n"]:
            if token in ("\n", ";"):
                if current:
                    statements.append(current)
                    current = []
            else:
                current.append(token)
        previous = None
        for ordinal, statement in enumerate(statements):
            if "=" in statement:
                equal = statement.index("=")
                names = [token for token in statement[:equal] if token != ","]
                # Packet id.go uses one name, optionally with a basic type.
                name = names[0]
                previous = statement[equal + 1:]
            else:
                name = statement[0]
            if previous is None:
                raise ValueError(f"constant without initializer: {name}")
            if "," in previous or ("=" in statement and statement.index("=") > 2):
                raise ValueError(f"unsupported multi-name constant: {statement}")
            value = integer_expression(previous, constants, ordinal)
            if name != "_":
                constants[name] = value
        index = end + 1
    return constants


def methods(text: str) -> list[dict]:
    items = [token for token in tokens(text) if token != "\n"]
    found = []
    for index, token in enumerate(items):
        if token != "func" or index + 1 >= len(items) or items[index + 1] != "(":
            continue
        receiver_end = close_index(items, index + 1)
        receiver = items[index + 2:receiver_end]
        if not receiver or receiver_end + 1 >= len(items):
            continue
        name = items[receiver_end + 1]
        if name not in ("ID", "Marshal"):
            continue
        start = receiver_end + 2
        while start < len(items) and items[start] != "{":
            start += 1
        if start == len(items):
            continue
        end = close_index(items, start)
        found.append({"receiver": receiver[-1], "method": name, "body": items[start + 1:end]})
    return found


def sdk_inventory(root: Path) -> dict:
    protocol = root / "minecraft/protocol"
    info_path = protocol / "info.go"
    info = info_path.read_text(encoding="utf-8")  # Fully read, never inferred from module name.
    info_tokens = [token for token in tokens(info) if token != "\n"]
    pin = {}
    for symbol in ("CurrentProtocol", "CurrentVersion"):
        index = info_tokens.index(symbol)
        if info_tokens[index + 1] != "=":
            raise ValueError(f"unsupported info.go declaration: {symbol}")
        pin[symbol] = json.loads(info_tokens[index + 2])
    packet_dir = protocol / "packet"
    id_path = packet_dir / "id.go"
    constants = parse_constants(id_path.read_text(encoding="utf-8"))
    packets = {}
    dynamic_ids = []
    protocol_symbols = {}
    for path in sorted(protocol.glob("*.go")):
        if path.name.endswith("_test.go"):
            continue
        text = path.read_text(encoding="utf-8")
        for symbol in re.findall(r'(?m)^type\s+([A-Z]\w*)\b', text):
            protocol_symbols[symbol] = {"file": str(path.relative_to(root)), "file_sha256": sha(path.read_bytes()), "tokens_sha256": sha(json.dumps(tokens(text)).encode())}
    for path in sorted(packet_dir.glob("*.go")):
        if path.name.endswith("_test.go"):
            continue
        raw = path.read_bytes()
        text = raw.decode("utf-8")
        declarations = methods(text)
        for declaration in declarations:
            if declaration["method"] != "ID":
                continue
            body = declaration["body"]
            if len(body) != 2 or body[0] != "return":
                dynamic_ids.append({"name": declaration["receiver"], "file": str(path.relative_to(root)), "file_sha256": sha(raw), "id_expression_tokens": body, "reason": "nonconstant ID method; no finite packet ID denominator"})
                continue
            packet_id = constants.get(body[1])
            if packet_id is None:
                packet_id = integer_expression(body[1:], constants, 0)
            name = declaration["receiver"]
            marshal = next((method["body"] for method in declarations if method["receiver"] == name and method["method"] == "Marshal"), None)
            full_tokens = tokens(text)
            refs = sorted({full_tokens[i + 2] for i in range(len(full_tokens) - 2) if full_tokens[i:i + 2] == ["protocol", "."]})
            packets[name] = {"id": packet_id, "id_constant": body[1], "name": name,
                             "file": str(path.relative_to(root)), "file_sha256": sha(raw),
                             "marshal_tokens": marshal, "marshal_tokens_sha256": sha(json.dumps(marshal).encode()) if marshal is not None else None,
                             "io_calls": sorted(set(re.findall(r'\bio\s*\.\s*(\w+)\s*\(', " ".join(marshal or [])))),
                             "protocol_references": refs, "directions": []}
    pool_path = packet_dir / "pool.go"
    pool = pool_path.read_text(encoding="utf-8")
    pool_tokens = [token for token in tokens(pool) if token != "\n"]
    for variable, direction, registration in (("serverOriginating", "S2C", "RegisterPacketFromServer"), ("clientOriginating", "C2S", "RegisterPacketFromClient")):
        if variable not in pool_tokens or not re.search(r'for\s+id,\s*pk\s*:=\s*range\s+' + variable + r'\s*\{\s*' + registration + r'\(id,\s*pk\)', pool):
            raise ValueError(f"unsupported pool direction registration: {pool_path}: {variable}")
        start = pool_tokens.index(variable)
        # The first braces belong to func() Packet's map value? No: signature
        # contains parentheses only; the first brace opens the map literal.
        start = pool_tokens.index("{", start)
        end = close_index(pool_tokens, start)
        block = " ".join(pool_tokens[start + 1:end])
        registrations = re.findall(r'(ID\w+)\s*:\s*func\s*\(\s*\)\s*Packet\s*\{\s*return\s*&\s*(\w+)\s*\{', block)
        if len(registrations) != len(re.findall(r':\s*func\b', block)):
            raise ValueError(f"unrecognized pool entry in {variable}")
        for id_symbol, name in registrations:
            if name not in packets or constants[id_symbol] != packets[name]["id"]:
                raise ValueError(f"pool/ID mismatch: {id_symbol}: {name}")
            packets[name]["directions"].append(direction)
    implemented_ids = {packet["id_constant"] for packet in packets.values()}
    # Preserve constants with no ID implementation in the denominator too.
    for symbol, value in constants.items():
        if symbol.startswith("ID") and symbol not in implemented_ids:
            packets[symbol[2:]] = {"id": value, "id_constant": symbol, "name": symbol[2:], "file": str(id_path.relative_to(root)), "file_sha256": sha(id_path.read_bytes()), "marshal_tokens": None, "marshal_tokens_sha256": None, "io_calls": [], "protocol_references": [], "directions": [], "implementation_missing": True}
    return {"root": str(root), "protocol": pin["CurrentProtocol"], "version": pin["CurrentVersion"],
            "info_sha256": sha(info_path.read_bytes()), "id_sha256": sha(id_path.read_bytes()), "pool_sha256": sha(pool_path.read_bytes()),
            "packets": packets, "protocol_types": protocol_symbols,
            "dynamic_id_implementations": dynamic_ids,
            "direction_limit": "pool.go declarations, not observed traffic; SDK serverOriginating TODO acknowledges over-registration"}


def cpp_function(text: str, name: str) -> tuple[str, int]:
    # A definition must open before the next semicolon. An empty aggregate
    # initializer in a default argument can also contain braces.
    parameters = r'\s*\((?:[^;{}]|\{\s*\})*?\)'
    match = re.search(r'\b' + re.escape(name) + parameters + r'\s*(?:noexcept\s*)?\{', text)
    if not match:
        raise ValueError(f"missing C++ definition: {name}")
    start = match.end() - 1
    items = tokens(text[start:])
    end = close_index(items, 0)
    return " ".join(items[:end + 1]), text.count("\n", 0, match.start()) + 1


def product_routes(repo: Path) -> dict:
    plugin_file = "src/MagicStar/MagicStar.cpp"
    plugin_path = repo / plugin_file
    login_admission_file = "src/MagicStar/Native/LoginAdmission.cpp"
    login_admission_path = repo / login_admission_file
    login_admission_text = login_admission_path.read_text(encoding="utf-8")
    native_ingress_file = "src/MagicStar/Native/PacketIngress.cpp"
    native_ingress_path = repo / native_ingress_file
    native_ingress_text = native_ingress_path.read_text(encoding="utf-8")
    bootstrap_file = "src/MagicStar/Native/ConnectionBootstrap.cpp"
    bootstrap_path = repo / bootstrap_file
    bootstrap_text = bootstrap_path.read_text(encoding="utf-8")
    egress_file = "src/MagicStar/Native/PacketEgress.cpp"
    egress_path = repo / egress_file
    egress_text = egress_path.read_text(encoding="utf-8")
    recipes_file = "src/MagicStar/Native/RecipePublication.cpp"
    recipes_path = repo / recipes_file
    recipes_text = recipes_path.read_text(encoding="utf-8")
    publication_file = "src/MagicStar/Native/InitialWorldPublication.cpp"
    publication_path = repo / publication_file
    publication_text = publication_path.read_text(encoding="utf-8")
    inventory_publication_file = "src/MagicStar/Native/P2168InventoryPublication.cpp"
    inventory_publication_path = repo / inventory_publication_file
    inventory_publication_text = inventory_publication_path.read_text(encoding="utf-8")
    packet_send_file = "src/MagicStar/Native/PacketSend.h"
    item_access_files = ("src/MagicStar/Native/ItemRegistryAccess.h",
                         "src/MagicStar/Native/ItemRegistryAccess.cpp")

    def source_line(source: str, marker: str, filename: str, start: int = 0) -> str:
        return f"{filename}:{source.count(chr(10), 0, source.index(marker, start)) + 1}"

    receive, _ = cpp_function(native_ingress_text, "native::receiveIngress")
    if "plugin . prepareLatestIngressFrame ( & peer , outData , captured " not in receive:
        raise ValueError("prepareLatestIngressFrame is not wired into native receiveIngress")
    ingress_dispatch, ingress_dispatch_line = cpp_function(native_ingress_text, "MagicStar::prepareLatestIngressFrame")
    ingress_path = native_ingress_path
    ingress_source = native_ingress_text
    ingress_owner_sources = {}
    selection_call = "return PrepareP2168IngressFrame ( selected , frame "
    if "if ( record . protocol == 2168 ) { return PrepareP2168Ingress ( record , captured " in ingress_dispatch:
        owner_file = "src/MagicStar/Native/P2168PacketIngress.cpp"
        ingress_path = repo / owner_file
        ingress_source = ingress_path.read_text(encoding="utf-8")
        owner, _ = cpp_function(ingress_source, "MagicStar::PrepareP2168Ingress")
        if selection_call not in owner:
            raise ValueError("2168 ingress frame preparation is not wired into its protocol owner")
        ingress_owner_sources[owner_file] = sha(ingress_path.read_bytes())
    elif selection_call not in ingress_dispatch:
        raise ValueError("2168 ingress handler is not wired into prepareLatestIngressFrame")
    ingress, ingress_line = cpp_function(ingress_source, "PrepareP2168IngressFrame")
    if "PrepareP2168IngressPayload" in ingress:
        ingress_path = repo / "src/MagicStar/PacketAdapters/P2168/P2168Ingress.h"
        ingress, ingress_line = cpp_function(ingress_path.read_text(encoding="utf-8"),
                                             "PrepareP2168IngressPayload")
    ingress_file = str(ingress_path.relative_to(repo).as_posix())
    ingress_evidence = f"{ingress_file}:{ingress_line}"
    broadcast_dispatch, _ = cpp_function(egress_text, "DispatchLatestSend")
    single_dispatch, _ = cpp_function(egress_text, "native::sendSingle")
    direct = " ".join(single_dispatch.split())
    pinned = ("snapshot = snapshotOutboundIdentifier ( source ) ;" in direct and
              "DispatchSelectedSend ( plugin , snapshot ? * snapshot : source , packet , recipientSubId , "
              "selected , origin , { } ) ;" in direct)
    original = ("DispatchSelectedSend ( plugin , source , packet , recipientSubId , selected , "
                "PacketSend { network , sendOriginal } , { } ) ;" in direct)
    if ("DispatchSelectedSend ( plugin , source , packet , recipientSubId , selected , origin , terrain )"
            not in broadcast_dispatch or not (pinned or original)):
        raise ValueError("single or broadcast egress no longer reaches the common packet dispatch")
    dispatch, dispatch_line = cpp_function(egress_text, "DispatchSelectedSend")
    dispatch_start = sum(map(len, egress_text.splitlines(keepends=True)[:dispatch_line - 1]))
    dispatch_wiring = " ".join(dispatch.split())
    route_call = ("if ( selected . protocol == 2168 ) {{ {}SendP2168Packet ( plugin , source , packet , "
                  "recipientSubId , selected , id , origin , {} ) ; return ; }}")
    reuse_arguments = ("broadcastBlockBody", "terrain")
    egress_owner_file = egress_file
    egress_owner_text = egress_text
    egress_owner_sources = {}
    if any(route_call.format("native :: ", argument) in dispatch_wiring for argument in reuse_arguments):
        egress_owner_file = "src/MagicStar/Native/P2168PacketEgress.cpp"
        egress_owner_bytes = (repo / egress_owner_file).read_bytes()
        egress_owner_text = egress_owner_bytes.decode("utf-8")
        egress_owner_sources[egress_owner_file] = sha(egress_owner_bytes)
    elif not any(route_call.format("", argument) in dispatch_wiring for argument in reuse_arguments):
        raise ValueError("2168 egress handler is not wired into DispatchSelectedSend")
    target, target_line = cpp_function(egress_owner_text, "SendP2168Packet")
    target_offset = sum(map(len, egress_owner_text.splitlines(keepends=True)[:target_line - 1]))
    native_path = repo / "src/MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
    native_text = native_path.read_text(encoding="utf-8")
    native, native_line = cpp_function(native_text, "IsP2168NativeBootstrapPacket")
    native_ids = [int(value) for value in re.findall(r'\bcase\s+(\d+)\s*:', native)]
    ingress_cases = [int(value) for value in re.findall(r'\bcase\s+(\d+)\s*:', ingress)]
    labels = re.findall(r'case\s+MinecraftPacketIds\s*::\s*(\w+)\s*:', target)
    routes = {CPP_ALIASES.get(label, label): {"status": "handled", "kind": "conversion_case", "cpp_symbol": label, "evidence": f"{egress_owner_file}:{target_line}"} for label in labels}
    if ("if ( id == MinecraftPacketIds :: StartGame ) { plugin . SendP2168StartGame "
            "( source , packet , recipientSubId , selected , origin ) ; return ; }" in target):
        coordinator, coordinator_line = cpp_function(publication_text, "MagicStar::SendP2168StartGame")
        prepare, _ = cpp_function(publication_text, "PrepareP2168StartGame")
        if not all(marker in coordinator for marker in (
                "PrepareP2168StartGame", "IsLatestConnectionCurrent",
                "ReserveP2168StartGame", "origin", "CompleteP2168StartGame")):
            raise ValueError("review changed 2168 StartGame coordinator")
        if "ConvertP2225StartGameToP2168Vanilla" not in prepare:
            raise ValueError("review changed 2168 StartGame preparation")
        routes["StartGame"] = {"status": "handled", "kind": "start_game_publication",
                               "cpp_symbol": "StartGame", "evidence": f"{publication_file}:{coordinator_line}"}
    # Explicit if branches are admitted only when their expected operation is
    # present, never by a catchall or by the packet's schema fingerprint.
    for label, operation, status in (("SetPlayerFurnaceOptions", "InspectP2168FurnaceOptions", "optional_omission"), ("ItemRegistryPacket", "PrepareP2168ItemRegistry", "handled")):
        if label == "ItemRegistryPacket" and (
            "if ( id == MinecraftPacketIds :: ItemRegistryPacket ) { plugin . SendP2168ItemRegistry ( source , packet , recipientSubId , selected , origin ) ; return ; }" in target
        ):
            coordinator, coordinator_line = cpp_function(inventory_publication_text, "MagicStar::SendP2168ItemRegistry")
            if not all(marker in coordinator for marker in (operation, "BeginP2168ItemRegistrySend", "AdvanceP2168ItemRegistrySend")):
                raise ValueError("review changed 2168 item registry coordinator")
            routes[CPP_ALIASES.get(label, label)] = {
                "status": status, "kind": operation, "evidence": f"{inventory_publication_file}:{coordinator_line}",
            }
        elif re.search(r'id\s*==\s*MinecraftPacketIds\s*::\s*' + label, target) and operation in target:
            routes[CPP_ALIASES.get(label, label)] = {"status": status, "kind": operation, "evidence": source_line(egress_owner_text, operation, egress_owner_file, target_offset)}
    if ("if ( id == MinecraftPacketIds :: CraftingData || id == MinecraftPacketIds :: UnlockedRecipes ) "
            "{ plugin . SendP2168Recipes ( source , packet , recipientSubId , selected , origin ) ; return ; }" in target):
        coordinator, coordinator_line = cpp_function(recipes_text, "MagicStar::SendP2168Recipes")
        if not all(marker in coordinator for marker in ("RouteP2168RecipeSend", "AdvanceP2168RecipeSend",
                                                        "ConvertP2225CraftingDataToP2168", "ConvertP2225RecipeUnlocksToP2168")):
            raise ValueError("review changed 2168 recipe coordinator")
        for label in ("CraftingData", "UnlockedRecipes"):
            routes[label] = {"status": "handled", "kind": "ordered_recipe_delivery",
                             "cpp_symbol": label, "evidence": f"{recipes_file}:{coordinator_line}"}
    capture = "PlayerVideoCapturePacket"
    if f"if ( id == MinecraftPacketIds :: {capture} ) {{ return ; }}" in target:
        routes["PlayerVideoCapture"] = {"status": "optional_omission", "kind": "retail_capture_unavailable",
                                       "evidence": source_line(egress_owner_text, f"id == MinecraftPacketIds::{capture}", egress_owner_file, target_offset)}
    optional_file = "src/MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
    optional_text = (repo / optional_file).read_text(encoding="utf-8")
    source_only_egress, _ = cpp_function(optional_text, "IsLegacySourceOnlyNotification")
    if "IsLegacySourceOnlyNotification ( wireId )" not in target:
        raise ValueError("review changed 2168 source-only notification wiring")
    for identifiers, labels, kind in (
        ((353, 359), ("ClientboundMatchmakingState", "ClientboundPlayAudioContent"), "source_only_optional_notification"),
        ((355,), ("ClientboundStonecutterSetRecipe",), "legacy_stonecutter_selection"),
        ((357,), ("SetPassengerOfBlock",), "legacy_block_seat_unavailable"),
    ):
        for identifier, label in zip(identifiers, labels):
            if f"id == {identifier}" not in source_only_egress:
                raise ValueError(f"missing explicit 2168 omission for {label}")
            routes[label] = {"status": "optional_omission", "kind": kind,
                             "evidence": source_line(optional_text, f"id == {identifier}", optional_file)}
    if all(marker in target for marker in ("MinecraftPacketIds :: EditorNetworkPacket",
                                            "CanSendP2168EditorNetwork", "ValidateLegacyEditorNetwork")):
        routes["EditorNetwork"] = {"status": "handled", "kind": "validated_editor_envelope",
                                   "evidence": source_line(egress_owner_text, "ValidateLegacyEditorNetwork", egress_owner_file, target_offset)}
    if 36 in native_ids and "PlayerActionType :: ChangeDimensionAck" in target:
        routes["PlayerAction"] = {"status": "trusted_native", "kind": "native_dimension_change_ack",
                                  "evidence": source_line(egress_owner_text, "PlayerActionType::ChangeDimensionAck", egress_owner_file, target_offset)}
    sound_sources = {}
    for label, operation, outcome, status, kind in (
        ("CameraSpline", "InspectP2168CameraSpline", "if ( success ) target = stream . mBuffer", "handled", "validated_spline_definitions"),
        ("RecordStarted", "ValidateP2225RecordStartedForP2168", "omitted =", "optional_omission", "validated_record_omitted"),
    ):
        if label in routes:
            case = target.split(f"case MinecraftPacketIds :: {label} :", 1)[1].split("break ;", 1)[0]
            projected_body = label == "CameraSpline" and "if ( success ) target = nativeBody ( )" in case
            anchor = f"case MinecraftPacketIds::{label}:"
            evidence = source_line(egress_owner_text, anchor, egress_owner_file, target_offset)
            if label == "RecordStarted" and "PrepareP2168SoundEgress" in target:
                # Include the remainder of the grouped cases after the subclient guard.
                wiring = target.split("case MinecraftPacketIds :: RecordStarted :", 1)[1].split("case MinecraftPacketIds ::", 1)[0]
                sound_file = "src/MagicStar/PacketAdapters/P2168/P2168Sound.h"
                sound_bytes = (repo / sound_file).read_bytes()
                sound_text = sound_bytes.decode("utf-8")
                sound, _ = cpp_function(sound_text, "PrepareP2168SoundEgress")
                call = "PrepareP2168SoundEgress ( static_cast < std :: uint32_t > ( id ) , nativeBody ( ) , target )"
                omit = "omitted = sound_status == packet_adapters :: P2168SoundEgressStatus :: Omitted ;"
                record = ("case 352 : return ValidateP2225RecordStartedForP2168 ( body ) == Status :: Omitted "
                          "? Egress :: Omitted : Egress :: Rejected ;")
                if call not in wiring or omit not in wiring or record not in sound.replace(" \n ", " "):
                    raise ValueError(f"review changed 2168 outbound policy: {label}")
                evidence = source_line(sound_text, "case 352:", sound_file)
                sound_sources[sound_file] = sha(sound_bytes)
            elif operation not in case or (outcome not in case and not projected_body):
                raise ValueError(f"review changed 2168 outbound policy: {label}")
            routes[label].update(status=status, kind=kind, evidence=evidence)
    for label in ("ContainerOpen", "ContainerClose"):
        if re.search(r'id\s*==\s*MinecraftPacketIds\s*::\s*' + label, target) and "IsP2168ContainerType" in target:
            routes[label] = {"status": "handled", "kind": "validated_container_type", "evidence": f"{egress_owner_file}:{target_line}"}
    for label in ("PlayStatus", "Disconnect", "NetworkSettings"):
        if re.search(r'id\s*==\s*MinecraftPacketIds\s*::\s*' + label, dispatch):
            routes[label] = {"status": "trusted_native", "kind": "explicit_control_branch", "evidence": f"{egress_file}:{dispatch_line}"}
    operation = "ProjectP2225DisconnectReasonToP2168"
    if "Disconnect" in routes and operation in dispatch:
        routes["Disconnect"] = {"status": "handled", "kind": "projected_terminal_reason",
                                "evidence": source_line(egress_text, operation, egress_file, dispatch_start)}
    chunk_file = "src/MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"
    chunk_path = repo / chunk_file
    chunk_text = chunk_path.read_text(encoding="utf-8")
    cache, _ = cpp_function(chunk_text, "ConvertChunkControl")
    ingress_policies = {}
    login_prefix = "packet_adapters::InspectLoginPrefix(frame, record.protocol)"
    if ("packet_adapters :: InspectLoginPrefix ( frame , record . protocol )" in ingress_dispatch
            and "record . loginState == LatestLoginState :: AwaitingLogin" in ingress_dispatch
            and "IsLatestLoginProtocolReady ( record . protocol )" in ingress_dispatch
            and "packet_adapters :: SharedWriteLoginProtocolVersion (" in ingress_dispatch):
        ingress_dispatch_start = sum(map(len, native_ingress_text.splitlines(keepends=True)[:ingress_dispatch_line - 1]))
        ingress_policies[1] = {"status": "handled", "kind": "login_state_machine",
                               "evidence": source_line(native_ingress_text, login_prefix, native_ingress_file, ingress_dispatch_start)}
    request_admission, _ = cpp_function(login_admission_text, "MagicStar::processRequest")
    request_arm = "armLatestLogin ( identity , latestPeer , protocol , * admission , captured )"
    request_wrapper, request_line = cpp_function(bootstrap_text, "handleRequestSettings")
    request_guard = ("if ( packet - > getId ( ) != MinecraftPacketIds :: RequestNetworkSettings ) "
                     "{ origin ( dispatcher , source , callback , packet ) ; return ; }")
    request_header = "NativeBootstrapHeader header { request . mClientNetworkVersion , request . mSenderSubId }"
    request_call = "auto disposition = plugin . processRequest ( source , header , captured ) ;"
    if (request_guard in request_wrapper and request_header in request_wrapper
            and request_call in request_wrapper and request_arm in request_admission):
        ingress_policies[193] = {"status": "handled", "kind": "network_settings_state_machine",
                                 "evidence": f"{bootstrap_file}:{request_line}"}
    server_owned = (18, 19, 32, 39, 40, 41, 326)
    state_notification_cases = " ".join(f"case {packet_id} :" for packet_id in server_owned)
    if any(f"{state_notification_cases} {outcome}" in ingress for outcome in ("break ;", "return { } ;")):
        for packet_id in server_owned:
            ingress_policies[packet_id] = {"status": "explicit_rejection", "kind": "server_owned_state_notification",
                                           "evidence": ingress_evidence}
    for packet_id, kind in ((94, "split_screen_outside_primary_route"),
                            (135, "blob_status_rejected"),
                            (156, "no_dedicated_violation_warning_handler"),
                            (305, "no_dedicated_entitlement_handler")):
        if re.search(rf"\bcase {packet_id} : (?:case \d+ : )*return (?:NetworkPeer :: DataStatus :: NoData|{{ Commit :: Discard , {{ }} }}) ;", ingress):
            ingress_policies[packet_id] = {"status": "explicit_rejection", "kind": kind,
                                           "evidence": ingress_evidence}
    for packet_id in (354, 356, 357, 358, 360):
        if re.search(rf"\bcase {packet_id} : (?:case \d+ : )*return {{ Commit :: Discard , {{ }} }} ;", ingress):
            ingress_policies[packet_id] = {"status": "explicit_rejection", "kind": "source_only_request", "evidence": ingress_evidence}
    if "ConvertP2168ChunkControlToP2225" in ingress and 129 in ingress_cases and 135 in ingress_cases:
        if ("converted . push_back ( '\\0' )" not in cache or
                "case 129 : if ( ! primary ) return { Commit :: Discard , { } }" not in ingress or
                ingress_policies.get(135, {}).get("kind") != "blob_status_rejected"):
            raise ValueError("review changed 2168 cache policy")
        ingress_policies[129] = {"status": "handled", "kind": "force_cache_disabled",
                                 "evidence": source_line(chunk_text, "if (id == 129)", chunk_file)}
        cache_miss = "if (id == MinecraftPacketIds::ClientCacheMissResponsePacket)"
        if ("if ( id == MinecraftPacketIds :: ClientCacheMissResponsePacket ) { return ; }" not in target
                or 136 in native_ids):
            raise ValueError("review changed 2168 cache miss response policy")
        routes["ClientCacheMissResponse"] = {
            "status": "unreachable_in_no_cache_flow",
            "kind": "omit_miss_response_without_cache",
            "evidence": source_line(egress_owner_text, cache_miss, egress_owner_file, target_offset),
        }
    return {"s2c_by_name": routes, "s2c_trusted_native_ids": native_ids, "c2s_by_id": ingress_policies,
            "c2s_declared_ids": ingress_cases, "ingress_evidence": ingress_evidence,
            "native_evidence": f"src/MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h:{native_line}",
            "source_sha256": {plugin_file: sha(plugin_path.read_bytes()),
                              login_admission_file: sha(login_admission_path.read_bytes()),
                              bootstrap_file: sha(bootstrap_path.read_bytes()),
                              **{filename: sha((repo / filename).read_bytes()) for filename in item_access_files},
                              native_ingress_file: sha(native_ingress_path.read_bytes()), egress_file: sha(egress_path.read_bytes()),
                              **ingress_owner_sources, **egress_owner_sources,
                              recipes_file: sha(recipes_path.read_bytes()), packet_send_file: sha((repo / packet_send_file).read_bytes()),
                              publication_file: sha(publication_path.read_bytes()),
                              inventory_publication_file: sha(inventory_publication_path.read_bytes()),
                              ingress_file: sha(ingress_path.read_bytes()), str(native_path.relative_to(repo)): sha(native_path.read_bytes()),
                              optional_file: sha((repo / optional_file).read_bytes()),
                              chunk_file: sha(chunk_path.read_bytes()), **sound_sources},
            "limits": ["Declared exact branches only; handled means an adapter/validator is selected, not all payloads supported.", "C2S includes the selected Login and RequestNetworkSettings state machine outside PrepareP2168IngressFrame.", "Trusted native is an existing product declaration, not an independent schema or ABI proof.", "Non-SDK LeviLaminaRuntimePacket optional registration is outside the SDK denominator.", "Aliases map SDK/C++ naming explicitly in CPP_ALIASES; unmapped names remain absent.", "Routing extraction is a conservative source-pattern recognizer, not a C++ control-flow proof; review branches after code changes."]}


def route_for(name: str, packet: dict | None, direction: str, routes: dict) -> dict:
    if packet is None or direction not in packet["directions"]:
        return {"status": "not_registered"}
    return declared_route([name], packet["id"], direction, routes)


def declared_route(names: list[str], packet_id: int, direction: str, routes: dict) -> dict:
    if direction == "C2S":
        if packet_id in routes.get("c2s_by_id", {}):
            return routes["c2s_by_id"][packet_id]
        if packet_id in routes["c2s_declared_ids"]:
            return {"status": "handled", "kind": "conversion_or_validated_control", "evidence": routes["ingress_evidence"]}
    else:
        for name in names:
            if name in routes["s2c_by_name"]:
                return routes["s2c_by_name"][name]
        if packet_id in routes["s2c_trusted_native_ids"]:
            return {"status": "trusted_native", "kind": "native_switch", "evidence": routes["native_evidence"]}
    return {"status": "absent"}


def audit(source: dict, target: dict, routes: dict) -> dict:
    route_applicable = source["protocol"] == 2225 and target["protocol"] == 2168
    rows = []
    for name in sorted(source["packets"].keys() | target["packets"].keys()):
        old, new = source["packets"].get(name), target["packets"].get(name)
        relation = "common" if old and new else "source_only" if old else "target_only"
        comparison = "not_comparable"
        if old and new and old["marshal_tokens"] is not None and new["marshal_tokens"] is not None:
            comparison = "same" if old["marshal_tokens"] == new["marshal_tokens"] else "different"
        refs = sorted(set((old or {}).get("protocol_references", []) + (new or {}).get("protocol_references", [])))
        dependencies = []
        for symbol in refs:
            left = source["protocol_types"].get(symbol)
            right = target["protocol_types"].get(symbol)
            dependencies.append({"symbol": symbol, "source": left, "target": right,
                                 "selected_file_tokens": "same" if left and right and left["tokens_sha256"] == right["tokens_sha256"] else "different_or_unresolved"})
        row = {"name": name, "family": FAMILY_BY_NAME.get(name, "unclassified"),
               "family_rule": "explicit_name_mapping" if name in FAMILY_BY_NAME else "manual_review_required",
               "presence": relation, "id_changed": bool(old and new and old["id"] != new["id"]),
               "source": {key: value for key, value in old.items() if key != "marshal_tokens"} if old else None,
               "target": {key: value for key, value in new.items() if key != "marshal_tokens"} if new else None,
               "direct_marshal_tokens": comparison,
               "transitive_status": "needs_transitive_review" if comparison == "same" else "not_proven",
               "selected_protocol_dependencies": dependencies,
               "complete_transitive_equal": False,
               "routes": {"S2C": route_for(name, old, "S2C", routes), "C2S": route_for(name, new, "C2S", routes)}}
        if not route_applicable:
            row["routes"] = {direction: {"status": "not_applicable", "reason": "scanned product adapter declares 2225-to-2168 only"} for direction in ("S2C", "C2S")}
        rows.append(row)
    return {"schema_version": 1, "source_pin": {key: value for key, value in source.items() if key not in ("packets", "protocol_types")},
            "target_pin": {key: value for key, value in target.items() if key not in ("packets", "protocol_types")},
            "counts": {"union": len(rows), "source": len(source["packets"]), "target": len(target["packets"]),
                       "presence": dict(Counter(row["presence"] for row in rows)),
                       "direct_marshal_tokens": dict(Counter(row["direct_marshal_tokens"] for row in rows)),
                       "families": dict(Counter(row["family"] for row in rows)),
                       "S2C_routes": dict(Counter(row["routes"]["S2C"]["status"] for row in rows)),
                       "C2S_routes": dict(Counter(row["routes"]["C2S"]["status"] for row in rows))},
            "family_mapping": {family: names.split() for family, names in FAMILIES.items()},
            "product_route_scope": {"source_protocol": 2225, "target_protocol": 2168, "applicable": route_applicable},
            "product_routes": routes, "rows": rows,
            "evidence_limits": ["All SDK ID constants plus packet ID-method receivers form the denominator, including unregistered/missing implementations.",
                                "Go lexical tokens retain string/numeric literals and token boundaries; comments and non-semantic whitespace are ignored. This is not compiler/type-check evidence.",
                                "Selected protocol type dependencies are packet-file protocol references mapped to declaring-file fingerprints; file-level differences can over-report.",
                                "Dependencies are not a complete transitive graph: IO implementations, helpers, constants, external modules, reflection and generated types remain unproved. All equal Marshal candidates need transitive review.",
                                "No same-schema result authorizes passthrough or production admission. Block/item identities, actor metadata, ABI and session/generation invariants require separate verification.",
                                "S2C routes use source pool; C2S routes use target pool. Unregistered entries are reported separately, never inferred from names.",
                                "No server, client, world-entry or gameplay validation was performed by this offline audit."]}


def official_inventory(directory: Path, protocol: int) -> tuple[dict, dict]:
    if (directory / "json").is_dir():
        directory = directory / "json"
    commit, expected_digest = MOJANG_PINS[protocol]
    files = sorted(directory.glob("*.json"), key=lambda path: path.name)
    digest = hashlib.sha256()
    packets = {}
    for path in files:
        raw = path.read_bytes().replace(b"\r\n", b"\n")
        file_hash = hashlib.sha256(raw)
        digest.update(path.name.encode() + b"\0" + file_hash.digest())
        schema = json.loads(raw)
        if not isinstance(schema, dict) or schema.get("x-protocol-version") != protocol:
            raise ValueError(f"{path}: expected protocol {protocol}")
        metadata = schema.get("$metaProperties", {})
        if "[cereal:packet]" not in metadata:
            continue
        identifier = metadata["[cereal:packet]"]
        if type(identifier) is not int or not 0 <= identifier < 1024 or identifier in packets:
            raise ValueError(f"{path}: invalid or duplicate official packet ID {identifier!r}")
        packets[identifier] = {"title": schema["title"], "file": path.name, "lf_sha256": file_hash.hexdigest()}
    if digest.hexdigest() != expected_digest:
        raise ValueError(f"{directory}: expected the complete Mojang json directory from {commit}; found {len(files)} files, fingerprint {digest.hexdigest()}")
    return packets, {"commit": commit, "json_files": len(files), "json_manifest_sha256": expected_digest}


def cloudburst_inventory(path: Path) -> dict:
    raw = path.read_bytes().replace(b"\r\n", b"\n")
    reader = csv.DictReader(raw.decode("utf-8").splitlines(), delimiter="\t")
    if reader.fieldnames != ["protocol", "id", "packet", "recipient", "serializer"]:
        raise ValueError(f"{path}: expected the magicstarPacketInventory TSV header")
    inventories = {2168: {}, 2225: {}}
    for row in reader:
        protocol, identifier = int(row["protocol"]), int(row["id"])
        if protocol not in inventories or not 0 <= identifier < 1024 or identifier in inventories[protocol]:
            raise ValueError(f"{path}:{reader.line_num}: invalid or duplicate registration")
        if row["recipient"] not in RECIPIENT_DIRECTIONS or not row["packet"] or not row["serializer"] or None in row:
            raise ValueError(f"{path}:{reader.line_num}: malformed codec registration")
        inventories[protocol][identifier] = {"packet": row["packet"], "recipient": row["recipient"],
                                             "directions": RECIPIENT_DIRECTIONS[row["recipient"]], "serializer": row["serializer"]}
    if sha(raw) != CLOUDBURST_TSV_SHA256:
        raise ValueError(f"{path}: TSV differs from the pinned {CLOUDBURST_COMMIT} inventory")
    return inventories


def coverage_by_id(source_sdk: dict, target_sdk: dict, routes: dict, source_official: Path,
                   target_official: Path, cloudburst_tsv: Path) -> dict:
    if (source_sdk["protocol"], target_sdk["protocol"]) != (2225, 2168):
        raise ValueError("pinned official inventory requires source protocol 2225 and target protocol 2168")
    cloudburst = cloudburst_inventory(cloudburst_tsv)
    versions = {}
    summaries = {}
    for sdk, schemas in ((source_sdk, source_official), (target_sdk, target_official)):
        version = sdk["protocol"]
        official, pin = official_inventory(schemas, version)
        go = {}
        for name, packet in sdk["packets"].items():
            go.setdefault(packet["id"], []).append({"name": name, "pool_directions": sorted(packet["directions"]),
                                                    "implementation_missing": packet.get("implementation_missing", False)})
        codec = cloudburst[version]
        entries = {}
        disagreements = []
        for identifier in sorted(official.keys() | go.keys() | codec.keys()):
            declarations = sorted(go.get(identifier, []), key=lambda packet: packet["name"])
            go_directions = {direction for packet in declarations for direction in packet["pool_directions"]}
            registration = codec.get(identifier)
            if not registration or not declarations:
                comparison = "missing_registry_entry"
            elif go_directions == set(registration["directions"]):
                comparison = "agree"
            else:
                comparison = "disagree"
                disagreements.append(identifier)
            entries[identifier] = {"mojang": official.get(identifier), "go_sdk": declarations,
                                   "cloudburst": registration, "registry_direction_comparison": comparison}
        versions[version] = entries
        summaries[version] = {"mojang_pin": pin, "official_count": len(official), "go_count": len(go), "cloudburst_count": len(codec),
                              "official_without_go": sorted(official.keys() - go.keys()),
                              "official_without_cloudburst": sorted(official.keys() - codec.keys()),
                              "go_outside_official": sorted(go.keys() - official.keys()),
                              "cloudburst_outside_official": sorted(codec.keys() - official.keys()),
                              "direction_disagreements": disagreements,
                              "official_direction_disagreements": sorted(official.keys() & set(disagreements))}
    rows = []
    for identifier in sorted(versions[2225].keys() | versions[2168].keys()):
        source, target = versions[2225].get(identifier), versions[2168].get(identifier)
        source_packet, target_packet = (entry and entry["mojang"] for entry in (source, target))
        presence = ("common" if target_packet else "source_only") if source_packet else ("target_only" if target_packet else "outside_official")
        paths = {}
        for direction, sender, recipient in (("S2C", source, target), ("C2S", target, source)):
            sender_schema, recipient_schema = (entry and entry["mojang"] for entry in (sender, recipient))
            registry = sender and sender["cloudburst"]
            names = [packet["name"] for packet in (sender or {}).get("go_sdk", [])]
            if sender_schema:
                names.append(sender_schema["title"].removesuffix("Packet"))
            if registry:
                names.append(registry["packet"].removesuffix("Packet"))
            declaration = declared_route(names, identifier, direction, routes)
            if presence == "outside_official":
                status = "outside_official_inventory"
            elif not sender_schema:
                status = "no_official_sender_packet_id"
            elif not registry:
                status = "unknown_direction"
            elif direction not in registry["directions"]:
                status = "not_in_cloudburst_direction"
            elif declaration["status"] != "absent":
                status = declaration["status"]
            elif not recipient_schema:
                status = "no_official_recipient_packet_id"
            else:
                status = "no_declared_route"
            paths[direction] = {"classification": status, "product_declaration": declaration}
        rows.append({"id": identifier, "official_presence": presence, "source_2225": source, "target_2168": target, "paths": paths})
    official_rows = [row for row in rows if row["official_presence"] != "outside_official"]
    common = [row for row in rows if row["official_presence"] == "common"]
    return {"versions": summaries, "cloudburst_pin": {"commit": CLOUDBURST_COMMIT, "lf_tsv_sha256": CLOUDBURST_TSV_SHA256},
            "official_common_count": len(common),
            "source_only_official_ids": [row["id"] for row in rows if row["official_presence"] == "source_only"],
            "target_only_official_ids": [row["id"] for row in rows if row["official_presence"] == "target_only"],
            "outside_both_official_ids": [row["id"] for row in rows if row["official_presence"] == "outside_official"],
            "official_classification_counts": {d: dict(Counter(row["paths"][d]["classification"] for row in official_rows)) for d in ("S2C", "C2S")},
            "common_classification_counts": {d: dict(Counter(row["paths"][d]["classification"] for row in common)) for d in ("S2C", "C2S")},
            "evidence_limits": ["Mojang packet roots identify IDs. They do not supply a structured direction or establish a BDS gameplay capability.",
                                "Cloudburst recipients and Go originating pools are independent declarations. Classification uses the sender version's Cloudburst direction. Disagreements and missing SDK entries remain visible.",
                                "A missing official ID on one side establishes only the absence of that ID. Alternate translations and server feature availability require separate evidence.",
                                "No declared route means this source scan found none. Whether a dedicated server supports the underlying feature remains unknown. SDK-only entries are outside the official denominator.",
                                "Product policy is source evidence for a selected adapter. Conditional payload support, client behavior, runtime authentication and world entry need separate verification."],
            "rows": rows}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-sdk", type=Path, default=SOURCE_SDK)
    parser.add_argument("--target-sdk", type=Path, default=TARGET_SDK)
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output-json", type=Path, required=True)
    parser.add_argument("--source-official", type=Path, help="Mojang 2225 checkout or its json directory at " + MOJANG_PINS[2225][0])
    parser.add_argument("--target-official", type=Path, help="Mojang 2168 checkout or its json directory at " + MOJANG_PINS[2168][0])
    parser.add_argument("--cloudburst-tsv", type=Path, help="magicstarPacketInventory registry from " + CLOUDBURST_COMMIT)
    args = parser.parse_args()
    inputs = (args.source_official, args.target_official, args.cloudburst_tsv)
    if any(inputs) and not all(inputs):
        parser.error("--source-official, --target-official and --cloudburst-tsv must be supplied together")
    source, target = sdk_inventory(args.source_sdk.resolve()), sdk_inventory(args.target_sdk.resolve())
    routes = product_routes(args.repo.resolve())
    report = audit(source, target, routes)
    if all(inputs):
        report["official_inventory"] = coverage_by_id(source, target, routes, *inputs)
    args.output_json.parent.mkdir(parents=True, exist_ok=True)
    args.output_json.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"source": report["source_pin"], "target": report["target_pin"], "counts": report["counts"], "output": str(args.output_json)}, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, StopIteration) as error:
        print(f"audit failed: {error}", file=sys.stderr)
        sys.exit(1)
