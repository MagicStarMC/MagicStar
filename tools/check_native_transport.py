"""Check the dedicated-server SDK's connector imports without starting or modifying BDS.

Exit 0 means the measurement ran, not that dual transport is supported.
The optional loopback check exchanges only local TCP/UDP marker bytes.
"""
import argparse
from contextlib import ExitStack
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import socket
import subprocess
from tempfile import TemporaryDirectory


SOURCE = Path(__file__).with_name("NativeTransportImports.cpp")
DEFAULT_PACKAGES = Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData" / "Local")) / ".xmake" / "packages"
FACTORY_SOURCE = SOURCE.with_name("NativeTransportFactoryImports.cpp")
OWNER_SOURCE = SOURCE.with_name("NativeTransportOwnerImports.cpp")
PROFILES = {"26.60.9": "17", "26.60.14": "21"}
CONTROLS = {"NetworkSystem::runEvents", "NetworkSystem::$onNewIncomingConnection",
            "NetworkSystem::$onConnectionClosed"}
FACTORY_CONTROLS = {"NetworkSystem::$ctor", "NetworkSystem::$dtor", "NetworkSystem::_sendInternal",
                    "RakNet::RakPeer::$ctor", "RakNet::RakPeer::$Shutdown"}
FACTORY_IMPORTS = FACTORY_CONTROLS | {
    "NetworkSystem::Dependencies::$dtor", "ServerNetworkSystem::getLocalNetworkId",
    "DedicatedServerInitialization::DedicatedServerInitializerImpl::$initializeServer",
    "RakNet::RakPeer::$Startup", "RakNet::RakPeer::$Receive", "RakNet::RakPeer::$DeallocatePacket",
    "RakNet::RakPeer::$CloseConnection", "RakNet::RakPeer::$SetApplicationHandshakeCompleted",
    "RakNetConnector::RakNetNetworkPeer::$sendPacket", "RakNetConnector::RakNetNetworkPeer::$_receivePacket",
    "NetherNetConnector::$ctor", "ServerNetherNetConnector::$OnSessionRequested",
    "ServerNetherNetConnector::$OnSessionOpen",
}
# A server-only C++ assertion, not a failure to resolve a library symbol.
FACTORY_SERVER_HEADER_ABSENT = ("NetherNetConnector::_getOrCreatePeer",)

OWNER_CONTROLS = {"NetworkSystem::$ctor", "NetworkPeer::$dtor", "NetworkPeer::$update",
                  "NetworkPeer::$isEncrypted", "RakNet::RakPeer::RakPeer", "RakPeerHelper::peerStartup"}
OWNER_IMPORTS = OWNER_CONTROLS | {
    "NetworkPeer::$vftable", "NetworkEnableDisableListener::$vftable", "Connector::$vftable",
    "RemoteConnector::$ctor", "RemoteConnector::$dtor", "RemoteConnector::RemoteConnector",
    "RemoteConnector::~RemoteConnector", "RakPeerHelper::RakPeerHelper", "RakPeerHelper::_startupInternal",
    "RakNetConnector::$setApplicationHandshakeCompleted", "RakNetConnector::$getIPv4Port",
    "DedicatedServerInitialization::initDedicatedServer",
}
# Ordinary declarations can generate direct undefined symbols, not import pointers.
# These exceptions deliberately measure the emitted C++ constructor/destructor names
# independently from the SDK's generated $ctor/$dtor thunks.
OWNER_PREFIXES = {
    "RakNet::RakPeer::RakPeer": "__imp_??0RakPeer@RakNet@@",
    "RakPeerHelper::RakPeerHelper": "??0RakPeerHelper@@",
    "RemoteConnector::RemoteConnector": "__imp_??0RemoteConnector@@",
    "RemoteConnector::~RemoteConnector": "??1RemoteConnector@@",
}


def run(*args):
    return subprocess.run(args, capture_output=True, text=True, errors="replace", check=True).stdout


def includes(sdk):
    manifest = (sdk / "manifest.txt").read_text(encoding="utf-8")
    if 'target_type = "server"' not in manifest or 'arch = "x64"' not in manifest:
        raise ValueError("Expected an x64 server package")
    yield sdk / "include"
    packages = sdk.parents[3]
    for name, digest, version in re.findall(
        r'([\w-]+)(?:"\])? = \{\s*buildhash = "([0-9a-f]{32})",\s*version = "([\w.-]+)"', manifest
    ):
        root = packages / name[0] / name / version / digest / "include"
        if root.is_dir():
            yield root
            if name == "concurrentqueue":
                yield root / "concurrentqueue" / "moodycamel"
            elif name == "stb":
                yield root / "stb"


def symbols(path, option):
    return set(run("llvm-nm", "--just-symbol-name", option, path).splitlines())


def import_name(symbol):
    if symbol.startswith("__imp_??0ServerNetherNetConnector@@"):
        return "ServerNetherNetConnector::ServerNetherNetConnector"
    match = re.match(r"__imp_\?([^@]+)@(NetworkSystem|ServerNetworkSystem|ServerNetherNetConnector|"
                     r"NetherNetConnector|RakNetConnector|NetherNetTransportFactory|NetworkSessionOwner)@@", symbol)
    if match:
        return f"{match[2]}::{match[1]}"


def exact_imports(undefined, names, overrides=None):
    # MSVC encodes non-template member names from the function outwards.
    # The double-at boundary matters: e.g. a peer with the same unqualified
    # name but a different owner does not satisfy the measurement.
    result = {}
    for name in sorted(names):
        prefix = (overrides or {}).get(name)
        if prefix is None:
            prefix = "__imp_?" + "@".join(reversed(name.split("::"))) + "@@"
        matches = sorted(sym for sym in undefined if sym.startswith(prefix))
        if len(matches) != 1:
            raise ValueError(f"Expected one exact SDK import for {name}, got {matches}")
        result[name] = matches[0]
    return result


def baseline_imports(undefined):
    wanted = {}
    for sym in sorted(undefined):
        name = import_name(sym)
        if name:
            if name in wanted:
                raise ValueError(f"Ambiguous SDK import for {name}")
            wanted[name] = sym
    if len(wanted) != 18:
        raise ValueError(f"Expected 18 distinct SDK imports, got {sorted(wanted)}")
    return wanted


def measure(sdk, runtime, prelink, work, *, probe="baseline"):
    source, controls = {
        "baseline": (SOURCE, CONTROLS),
        "factory": (FACTORY_SOURCE, FACTORY_CONTROLS),
        "owner": (OWNER_SOURCE, OWNER_CONTROLS),
    }[probe]
    obj = work / "probe.obj"
    lib = work / "lib" / "bedrock_runtime_api.lib"
    lib.parent.mkdir()
    run("clang-cl", "/c", "/MD", "/O1", "/std:c++20", "/EHsc", "/utf-8", "/DLL_PLAT_S",
        "/DNOMINMAX", "/DUNICODE", "/DENTT_PACKED_PAGE=128", "/DENTT_SPARSE_PAGE=4096", "/DENTT_NO_MIXIN",
        *[f"/I{root}" for root in includes(sdk)], source, f"/Fo{obj}")
    run(prelink, "server-windows-x64", work, runtime, obj)
    undefined = symbols(obj, "--undefined-only")
    if probe == "factory":
        wanted = exact_imports(undefined, FACTORY_IMPORTS)
    elif probe == "owner":
        wanted = exact_imports(undefined, OWNER_IMPORTS, OWNER_PREFIXES)
    else:
        wanted = baseline_imports(undefined)
    provided = symbols(lib, "--defined-only")
    linked = []
    unavailable = []
    for index, (name, sym) in enumerate(sorted(wanted.items())):
        # Prelink can succeed while silently omitting unresolved imports.
        # Force the exact decorated import into a separate, never-loaded PE.
        dll = work / f"{index}.dll"
        link = subprocess.run(["lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                               f"/include:{sym}", lib, f"/out:{dll}"], capture_output=True, text=True)
        if link.returncode == 0 and sym in provided and dll.is_file():
            linked.append(name)
        elif link.returncode != 0 and sym not in provided and "undefined symbol" in link.stderr:
            unavailable.append(name)
        else:
            raise RuntimeError(f"Inconsistent import check for {name}: {link.stderr}")
    if not controls.issubset(linked):
        raise ValueError("Positive SDK import control failed")
    result = {"sdk": sdk.parent.name, "runtime": runtime.parents[2].name,
              "runtime_sha256": sha256(runtime.read_bytes()).hexdigest(),
              "linked": linked, "unresolved": unavailable}
    if probe != "baseline":
        result["scope"] = "compile_and_link_only"
    if probe == "factory":
        result["server_header_absent"] = FACTORY_SERVER_HEADER_ABSENT
    return result


def loopback_endpoints(port, data_port):
    if port is None:
        if data_port is not None:
            raise ValueError("--webrtc-data-port requires --loopback-port")
        return None, None
    if not 1 <= port <= 65535 or (data_port is not None and not 1 <= data_port <= 65535):
        raise ValueError("invalid loopback port")
    if port == data_port:
        raise ValueError("WebRTC data probe needs a different UDP port")
    join = ("127.0.0.1", port)
    return join, ("127.0.0.1", data_port) if data_port is not None else None


def local_socket(kind, address):
    sock = socket.socket(socket.AF_INET, kind)
    try:
        sock.settimeout(3)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        sock.bind(address)
        return sock
    except BaseException:
        sock.close()
        raise


def require_exclusive(kind, address):
    try:
        with local_socket(kind, address):
            raise RuntimeError("Duplicate exclusive bind succeeded")
    except OSError as error:
        if getattr(error, "winerror", None) not in (10048, 10013):
            raise


def check_loopback(port, data_port=None):
    address, data_address = loopback_endpoints(port, data_port)
    if address is None:
        raise ValueError("missing loopback port")
    endpoints = [(socket.SOCK_DGRAM, address), (socket.SOCK_STREAM, address)]
    if data_address is not None:
        endpoints.append((socket.SOCK_DGRAM, data_address))
    with ExitStack() as listeners:
        sockets = [listeners.enter_context(local_socket(kind, addr)) for kind, addr in endpoints]
        udp, tcp, *data = sockets
        tcp.listen(1)
        with socket.create_connection(address, timeout=3) as client, socket.socket(type=socket.SOCK_DGRAM) as sender:
            with tcp.accept()[0] as conn:
                conn.settimeout(3)
                client.sendall(b"T")
                sender.sendto(b"U", address)
                if data:
                    sender.sendto(b"D", data_address)
                if conn.recv(1) != b"T" or udp.recvfrom(2)[0] != b"U":
                    raise RuntimeError("Loopback transport mismatch")
                if data and data[0].recvfrom(2)[0] != b"D":
                    raise RuntimeError("Loopback data socket mismatch")
                client.shutdown(socket.SHUT_WR)
                if conn.recv(1):
                    raise RuntimeError("TCP client did not close")
            # A duplicate registration must fail without taking down any original socket.
            for kind, addr in endpoints:
                require_exclusive(kind, addr)
            with socket.create_connection(address, timeout=3) as retry:
                with tcp.accept()[0] as accepted:
                    accepted.settimeout(3)
                    retry.shutdown(socket.SHUT_WR)
                    if accepted.recv(1):
                        raise RuntimeError("TCP reconnect failed")
            sender.sendto(b"R", address)
            if udp.recvfrom(2)[0] != b"R":
                raise RuntimeError("Original UDP listener lost")
            if data:
                sender.sendto(b"S", data_address)
                if data[0].recvfrom(2)[0] != b"S":
                    raise RuntimeError("Original UDP data listener lost")
    with ExitStack() as listeners:
        for kind, addr in endpoints:
            listeners.enter_context(local_socket(kind, addr))
        result = {"address": address, "scope": "winsock_only", "exclusive_rebind": True}
        if data_address is not None:
            result["separate_udp_data_address"] = data_address
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packages", type=Path, default=DEFAULT_PACKAGES)
    parser.add_argument("--factory-paths", action="store_true", help="also measure native construction prerequisites")
    parser.add_argument("--owner-paths", action="store_true", help="also measure ordinary owner and startup APIs")
    parser.add_argument("--loopback-port", type=int, help="also test same-port Winsock binds on 127.0.0.1")
    parser.add_argument("--webrtc-data-port", type=int, help="include a separate loopback UDP data socket")
    args = parser.parse_args()
    try:
        loopback_endpoints(args.loopback_port, args.webrtc_data_port)
    except ValueError as error:
        parser.error(str(error))
    packages = args.packages.resolve()
    prelink = next((packages / "p/prelink/v0.8.8").glob("*/bin/prelink.exe"))
    report = {"scope": "server_imports_only", "profiles": []}
    categories = [("profiles", "baseline")]
    if args.factory_paths:
        categories.append(("factory_profiles", "factory"))
    if args.owner_paths:
        categories.append(("owner_profiles", "owner"))
    for key, _ in categories:
        report[key] = []
    for version, revision in PROFILES.items():
        manifests = (packages / "l/levilamina" / version).glob("*/manifest.txt")
        sdk, = [m.parent for m in manifests if 'target_type = "server"' in m.read_text(encoding="utf-8")]
        runtimes = list((packages / f"b/bedrockdata/v26.60.6-server.{revision}").glob("*/bin/bedrock_runtime_data"))
        if len({sha256(p.read_bytes()).digest() for p in runtimes}) != 1:
            raise ValueError(f"Missing or ambiguous server runtime {revision}")
        for key, probe in categories:
            with TemporaryDirectory() as temp:
                report[key].append(measure(sdk, runtimes[0], prelink, Path(temp), probe=probe))
    if args.loopback_port is not None:
        report["loopback"] = check_loopback(args.loopback_port, args.webrtc_data_port)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.stderr[-3000:] or error.stdout[-3000:]) from error
