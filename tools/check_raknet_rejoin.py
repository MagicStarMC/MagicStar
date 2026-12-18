"""Exercise two local RakNet slots without sending Login. Requires an empty lab."""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from check_managed_raknet import patched_module, run_raknet_tests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=19132, help="shared IPv4 port on loopback")
    port = parser.parse_args().port
    if not 1 <= port <= 65535:
        parser.error("port must be between 1 and 65535")
    with TemporaryDirectory() as temp:
        work = Path(temp)
        build = patched_module(work)
        # This test process dials serially. Reuse only the ID it generated for
        # its second connection, leaving the first connection undisturbed.
        (work / "raknet" / "rejoin_lab.go").write_text(
            'package raknet\nimport "sync/atomic"\n'
            'func RepeatLastDial() { atomic.AddInt64(&dialerID, -1) }\n',
            encoding="utf-8")
        run_raknet_tests(build, tag="rejoinlab", timeout="3m", expected=["TestLabRejoin"],
                         arguments=["-test.run=^TestLabRejoin$", "-probe-lab", "-probe-pairs", f"-probe-port={port}"])


if __name__ == "__main__":
    main()
