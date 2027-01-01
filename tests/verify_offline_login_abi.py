"""Smoke-test the Windows companion's real C ABI with ephemeral local keys."""
import base64
import ctypes as c
import json
from pathlib import Path
import struct
import sys

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature


class Identity(c.Structure):
    _fields_ = [("xuid", c.c_char * 32), ("name", c.c_char * 64), ("key", c.c_char * 256),
                ("uuid", c.c_char * 37), ("self", c.c_char * 37)]


def encode(payload):
    return base64.urlsafe_b64encode(payload).rstrip(b"=")


def member(raw):
    return struct.pack("<I", len(raw)) + raw


def check(path):
    assert c.sizeof(Identity) == 426 and Identity.self.offset == 389
    library = c.CDLL(str(path.resolve()))
    verify = library.VerifyOfflineLoginV1
    verify.argtypes = [c.c_void_p, c.c_uint32, c.POINTER(Identity)]
    verify.restype = c.c_int
    key = ec.generate_private_key(ec.SECP384R1())
    public = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    cpk = base64.b64encode(public).decode()

    def signed(claims):
        body = encode(b'{"alg":"ES384"}') + b"." + encode(json.dumps(claims).encode())
        r, s = decode_dss_signature(key.sign(body, ec.ECDSA(hashes.SHA384())))
        return body + b"." + encode(r.to_bytes(48, "big") + s.to_bytes(48, "big"))

    self_id = "33a01a05-65c7-4d26-8bf4-000000000001"
    token = signed({"cpk": cpk, "xname": "OfflineTester", "xid": "123"}).decode()
    outer = json.dumps({"AuthenticationType": 2, "Token": token}).encode()
    request = member(outer) + member(signed({"SelfSignedId": "{" + self_id.upper() + "}"}))
    # No input NUL terminator. All output fields must fit before their terminators.
    wire = (c.c_ubyte * len(request)).from_buffer_copy(request)
    result = Identity()
    assert verify(wire, len(wire), None) == 0
    for ptr, length in [(None, 0), (None, len(wire)), (wire, 1 << 21), (wire, 0), (wire, len(wire) - 1)]:
        c.memset(c.byref(result), 0xFF, c.sizeof(result))
        assert verify(ptr, length, c.byref(result)) == 0 and not any(bytes(result))
    assert verify(wire, len(wire), c.byref(result)) == 4
    assert (result.xuid, result.name, result.key, result.uuid, result.self) == (
        b"10799783341309477835", b"OfflineTester", cpk.encode(),
        b"36f9f589-9a36-35b5-a2db-4c5655c82b1e", self_id.encode())
    assert all(bytes(result)[offset] == 0 for offset in (31, 95, 351, 388, 425))
    print("VerifyOfflineLoginV1 ABI passed: null, oversize, truncation, raw input, 426-byte identity, status=4")

    legacy = library.VerifyLegacySelfSignedV1
    legacy.argtypes = verify.argtypes
    legacy.restype = verify.restype
    # ViaBedrock uses a placeholder Certificate alongside its self-signed multiplayer token.
    token = signed({"aud": "api://auth-minecraft-services/multiplayer", "cpk": cpk,
                    "xname": "OfflineTester", "xid": "123"}).decode()
    certificate = signed({"identityPublicKey": cpk, "extraData": {"displayName": "OfflineTester"}}).decode()
    bare = {"chain": [certificate]}
    client = member(signed({"SelfSignedId": self_id}))
    local = Identity()
    profiles = set()
    for outer in ({"AuthenticationType": 2, "Certificate": '{"chain":[".."]}\n', "Token": token},
                  bare, {"AuthenticationType": 2, "Certificate": json.dumps(bare), "Token": ""}):
        raw = member(json.dumps(outer).encode()) + client
        assert legacy(raw, len(raw), c.byref(local)) == 4
        assert local.key == result.key and local.self == result.self and local.xuid not in (b"123", result.xuid)
        assert local.uuid != result.uuid
        profiles.add((local.uuid, local.xuid))
    assert len(profiles) == 1
    print("VerifyLegacySelfSignedV1 ABI passed for token, bare chain and wrapped certificate")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
