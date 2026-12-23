"""Build the isolated RakNet DLL, exercise its ABI and link the LL lab peer. Never starts BDS."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import re
import subprocess
import shutil
from tempfile import TemporaryDirectory

from check_native_transport import DEFAULT_PACKAGES, includes

root = Path(__file__).resolve().parents[1]
source = root / "tools/managed_raknet"


def transport_sources():
    # Include the local go-raknet patcher and the ABI tests that qualify the DLL.
    digest = sha256()
    for path in sorted([Path(__file__), source / "go.mod", source / "go.sum",
                        *source.glob("*.go"), *source.glob("testdata/*.go")]):
        digest.update(path.relative_to(root).as_posix().encode() + b"\0")
        digest.update(sha256(path.read_bytes().replace(b"\r\n", b"\n")).digest())
    return digest.digest()


def checked_header(header, dll):
    pair = sha256(transport_sources() + sha256(header).digest() + sha256(dll).digest()).hexdigest()
    stamp = f"msrak-pair-sha256:{pair}".encode("ascii")
    return header + b'\n#define MAGICSTAR_TESTED_RAKNET_PAIR "' + stamp + b'"\n', stamp


def require_test_passes(transcript, names):
    # A filter that matches no tests can still exit successfully.
    passes = re.findall(rb"^--- PASS: (Test\w+) \(\d+(?:\.\d+)?s\)\r?$", transcript, re.MULTILINE)
    for name in names:
        if passes.count(name.encode("ascii")) != 1 or b"(cached)" in transcript:
            raise ValueError(f"{name} did not run exactly once without caching")


def run_raknet_tests(module, *, timeout, expected, arguments=(), tag=None, env=None):
    # Windows firewall rules match the executable's absolute path. Hold the
    # lock through exit so another invocation cannot swap in a different suite.
    directory = root / "build/local-probes/raknet"
    directory.mkdir(parents=True, exist_ok=True)
    executable = directory / "MagicStarRakNetCheck.exe"
    with (directory / "probe.lock").open("a+b") as lock:
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        # A package with no test files may compile successfully without
        # producing an image. Never reuse an earlier executable in that case.
        with TemporaryDirectory(dir=directory) as stage:
            fresh = Path(stage) / executable.name
            subprocess.run(["go", "test", "-c", "-mod=readonly", "-o", fresh,
                            *([f"-tags={tag}"] if tag else []), "."], cwd=module, env=env, check=True)
            fresh.replace(executable)
        tests = subprocess.run([executable, "-test.count=1", f"-test.timeout={timeout}", "-test.v",
                                *arguments], cwd=module, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    print(tests.stdout.decode(errors="replace").rstrip(), flush=True)
    tests.check_returncode()
    require_test_passes(tests.stdout, expected)


def check_listener(module, *, offline):
    for filename in ("retry_test.go", "queue_test.go"):
        shutil.copyfile(source / "testdata" / filename, module / ("magicstar_" + filename))
    names = ["TestManagedPendingIdentity", "TestManagedQueueIsolation", "TestManagedReceiveBudget"]
    if not offline:
        names.append("TestManagedHandshakeRetry")
    run_raknet_tests(module, timeout="25s", expected=names, arguments=["-test.run=^(" + "|".join(names) + ")$"],
                     env=dict(os.environ, CGO_ENABLED="0"))


def patched_module(work):
    # Keep the GUID on the accepted Conn, never in a side table indexed by UDP
    # address. Apply only to the build, without writing the shared module cache.
    subprocess.run(["go", "mod", "download", "github.com/sandertv/go-raknet"], cwd=source, check=True)
    subprocess.run(["go", "mod", "verify"], cwd=source, check=True)
    module = Path(subprocess.check_output(
        ["go", "list", "-m", "-f", "{{.Dir}}", "github.com/sandertv/go-raknet"],
        cwd=source, text=True).strip())
    if not module.is_absolute() or not (module / "handler.go").is_file():
        raise ValueError("missing pinned RakNet module")
    replacements = {
        "conn.go": [
            ("type Conn struct {", "type Conn struct {\n\tclientGUID uint64"),
            ("func newConn(", "func (c *Conn) ClientGUID() uint64 { return c.clientGUID }\n\nfunc newConn("),
            ('\t"github.com/sandertv/go-raknet/internal"\n', ''),
            ("packets *internal.ElasticChan[[]byte]", "packets managedInbox"),
            ("\t\tpackets:        internal.Chan[[]byte](4, 4096),\n", ""),
            ("conn.packets.Send(b)", "return conn.packets.offer(b)"),
        ],
        "dial.go": [("if err := conn.send((&message.ConnectionRequest{",
                     "conn.clientGUID = uint64(state.id)\n\tif err := conn.send((&message.ConnectionRequest{")],
        "handler.go": [
            ("h.handleOpenConnectionRequest2(b[1:], addr)", "h.handleOpenConnectionRequest2(b[1:], addr, nil)"),
            ("handleOpenConnectionRequest2(b []byte, addr net.Addr)",
             "handleOpenConnectionRequest2(b []byte, addr net.Addr, pending *Conn)"),
            # Keep the pinned decoder, current/previous cookie validation and
            # GUID sign checks on the retry path. Never issue a second peer.
            ("data, _ := (&message.OpenConnectionReply2{",
             "if pending != nil && (pending.clientGUID != uint64(pk.ClientGUID) || pending.mtu != mtuSize) {\n"
             "\t\treturn nil\n\t}\n\tdata, _ := (&message.OpenConnectionReply2{"),
            ("\tgo func() {\n\t\tconn := newConn(h.l.conn, addr, mtuSize, h)\n"
             "\t\th.l.connections.Store(resolve(addr), conn)",
             "\tif pending != nil { return nil }\n"
             "\tconn := newConn(h.l.conn, addr, mtuSize, h)\n"
             "\tconn.clientGUID = uint64(pk.ClientGUID)\n"
             "\th.l.connections.Store(resolve(addr), conn)\n\tgo func() {"),
            ("return conn.send(&message.ConnectionRequestAccepted{",
             'if uint64(pk.ClientGUID) != conn.clientGUID { return fmt.Errorf("GUID mismatch") }\n'
             '\treturn conn.send(&message.ConnectionRequestAccepted{'),
            ("h.l.connections.Delete(resolve(conn.raddr))",
             "h.l.connections.CompareAndDelete(resolve(conn.raddr), conn)"),
            ("case <-h.l.closed:", "case <-conn.ctx.Done(): return\n\t\tcase <-h.l.closed:"),
            ("h.l.incoming <- conn", "select { case h.l.incoming <- conn: case <-conn.ctx.Done(): "
             "case <-h.l.closed: conn.Close() }"),
        ],
        # The upstream listener closes the channel concurrently with a final
        # handshake. Signal shutdown through closed on both sides instead.
        "listener.go": [
            ("close(listener.incoming)", "_ = listener.Close()"),
            ("conn, ok := <-listener.incoming\n\tif !ok {",
             "select { case conn := <-listener.incoming: return conn, nil; case <-listener.closed:"),
            ("Err: ErrListenerClosed}\n\t}\n\treturn conn, nil", "Err: ErrListenerClosed}\n\t}"),
            ("if err := conn.receive(b); err != nil {\n\t\t\tconn.closeImmediately()\n"
             "\t\t\treturn err\n\t\t}\n\t\treturn nil", "return listener.handleRegistered(conn, b)"),
        ],
    }
    local = work / "raknet"
    shutil.copytree(module, local, copy_function=shutil.copyfile)
    shutil.copyfile(source / "testdata/managed_receive.go", local / "managed_receive.go")
    for name, edits in replacements.items():
        original, target = module / name, local / name
        body = original.read_text(encoding="utf-8")
        for old, new in edits:
            if body.count(old) != 1:
                raise ValueError(f"unexpected RakNet source in {name}")
            body = body.replace(old, new)
        target.write_text(body, encoding="utf-8")
    # Go records replacement paths in the DLL even with -trimpath. Keep both
    # modules in one temporary tree and reference the patched copy relatively.
    build = work / "bridge"
    build.mkdir()
    for path in [*source.glob("*.go"), source / "go.sum"]:
        shutil.copyfile(path, build / path.name)
    (build / "go.mod").write_text((source / "go.mod").read_text(encoding="utf-8") +
                                  '\nreplace github.com/sandertv/go-raknet => ../raknet\n', encoding="utf-8")
    return build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="new directory for the tested loopback DLL and C header")
    parser.add_argument("--offline", action="store_true", help="use cached modules, skip all socket tests")
    parser.add_argument("--packages", type=Path, default=DEFAULT_PACKAGES, help="xmake package directory")
    args = parser.parse_args()
    if args.output and args.output.exists():
        parser.error("--output must name a new directory. Existing transport was not rebuilt.")
    inputs = transport_sources()
    packages = args.packages.resolve()
    if args.offline:
        os.environ.update(GOPROXY="off", GOTOOLCHAIN="local")
    sdk, = (packages / "l/levilamina/26.60.9").glob("*/include/mc/network/NetworkSystem.h")
    sdk = sdk.parents[3]
    prelink = next((packages / "p/prelink/v0.8.8").glob("*/bin/prelink.exe"))
    runtime = next((packages / "b/bedrockdata/v26.60.6-server.17").glob("*/bin/bedrock_runtime_data"))
    with TemporaryDirectory() as temp:
        work = Path(temp)
        (work / "lib").mkdir()
        admission = work / "admission.exe"
        subprocess.run(["clang-cl", "/nologo", "/MD", "/O2", "/std:c++20", "/EHsc",
                        f"/I{root / 'src'}", root / "tests/ManagedRakLabTests.cpp",
                        f"/Fo{work / 'admission.obj'}", f"/Fe{admission}"], check=True)
        subprocess.run([admission], check=True)
        dll = work / "msrak.dll"
        build = patched_module(work)
        check_listener(work / "raknet", offline=args.offline)
        if not args.offline:
            # Limit -probe-lab to the self-contained loopback listener. Other
            # lab tests with that flag require a running isolated BDS.
            run_raknet_tests(build, timeout="15s", expected=["TestForwardedClientSettings"],
                             arguments=["-test.run=^TestForwardedClientSettings$", "-probe-lab"],
                             env=dict(os.environ, CGO_ENABLED="0"))
        subprocess.run(["go", "build", "-mod=readonly", "-trimpath", "-buildvcs=false",
                        "-tags=managedrak", "-buildmode=c-shared", "-o", dll, "."], cwd=build,
                       env=dict(os.environ, CGO_ENABLED="1", CC="zig cc -target x86_64-windows-gnu"), check=True)
        run_raknet_tests(build, timeout="60s", tag="managedrak",
                         expected=["TestSettingsReply"] if args.offline else ["TestSettingsReply", "TestLoopbackDLL"],
                         arguments=["-test.skip=^TestLoopbackDLL$"] if args.offline else [],
                         env=dict(os.environ, CGO_ENABLED="0", MSRAK_DLL=str(dll)))
        native = source / "native"
        obj = work / "peer.obj"
        subprocess.run(["llvm-dlltool", "-m", "i386:x86-64", "-d", native / "msrak.def",
                        "-l", work / "msrak.lib"], check=True)
        subprocess.run(["clang-cl", "/c", "/MD", "/O1", "/std:c++20", "/EHsc", "/utf-8", "/DLL_PLAT_S",
                        "/DNOMINMAX", "/DUNICODE", "/DENTT_PACKED_PAGE=128", "/DENTT_SPARSE_PAGE=4096",
                        "/DENTT_NO_MIXIN", f"/I{work}", f"/I{root / 'src'}", *[f"/I{p}" for p in includes(sdk)],
                        native / "ManagedRakPeer.cpp", f"/Fo{obj}"], check=True)
        subprocess.run([prelink, "server-windows-x64", work, runtime, obj], check=True)
        subprocess.run(["clang-cl", "/LD", "/MD", obj, work / "lib/bedrock_runtime_api.lib",
                        sdk / "lib/LeviLamina.lib", work / "msrak.lib", f"/Fe{work}/peer.dll"], check=True)
        if args.output:
            if inputs != transport_sources():
                raise ValueError("Transport sources changed during verification. Rebuild the transport.")
            args.output.mkdir(parents=True, exist_ok=False)
            header = (work / "msrak.h").read_bytes()
            if not args.offline:
                header, _ = checked_header(header, dll.read_bytes())
            (args.output / "msrak.h").write_bytes(header)
            shutil.copyfile(dll, args.output / "msrak.dll")
        print("Offline tests and SDK link only. No sockets or BDS." if args.offline else
              "Loopback RakNet and SDK link only. No BDS or NetherNet session.")


if __name__ == "__main__":
    main()
