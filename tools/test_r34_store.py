"""Synthetic store tests. No game, USB device or external network required."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import tempfile
import time
import unittest

if __package__:
    from . import r34_store as host
else:
    import r34_store as host


def receive(sock, n):
    data = bytearray()
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk:
            raise EOFError
        data.extend(chunk)
    return bytes(data)


def response(sock):
    magic, status, size = struct.unpack("<4sII", receive(sock, 12))
    if magic != b"VGD1" or size > 1 << 20:
        raise ValueError("bad header")
    return status, receive(sock, size)


class StoreTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.root = self.folder / "game"
        self.root.mkdir()
        self.names = ("data/z.bin", "B.bin", "data/đồ họa.bin")
        self.blob = bytes(range(256)) * 4097
        self.data = [self.blob, b"abcd", b"abc"]
        for i, name in enumerate(self.names):
            file = self.root / name
            file.parent.mkdir(exist_ok=True)
            file.write_bytes(self.data[i])
            self.record(i, name)
        self.store = host.Store(self.root)
        self.token = secrets.token_bytes(32)

    def record(self, i, name):
        text = json.dumps(dict(remoteName=name, fileSize=len(self.data[i]),
                               md5=hashlib.md5(self.data[i], usedforsecurity=False).hexdigest().upper()))
        (self.root / host.manifest.LISTS[i]).write_text(text, encoding="utf8")

    def request(self, index=0, offset=1, length=2, magic=b"VGR1", token=None, snapshot=None):
        return struct.pack("<4s32s32sIQI", magic, token or self.token, snapshot or self.store.snapshot,
                           index, offset, length)

    def connect(self, server):
        return socket.create_connection(("127.0.0.1", server.port), timeout=3)

    def test_index(self):
        rows = [(self.names[i], len(self.data[i]), hashlib.md5(self.data[i], usedforsecurity=False).hexdigest())
                for i in (1, 0, 2)]
        self.assertEqual(self.store.rows, rows)
        self.store.rows.clear()
        self.assertEqual(self.store.rows, rows)
        self.assertEqual(self.store.snapshot, host.Store(self.root).snapshot)
        expected = b"VGI1" + self.store.snapshot + struct.pack("<I", 3)
        for name, size, _ in rows:
            expected += struct.pack("<QH", size, len(name.encode())) + name.encode()
        dest = self.folder / "index.bin"
        self.store.write_index(dest)
        self.assertEqual(dest.read_bytes(), expected)

    def test_ranges(self):
        self.assertEqual(self.store.read(2, 2, 1), b"c")
        self.assertEqual(self.store.read(1, 256, 1 << 20), self.blob[256:])
        for args in [(-1, 0, 1), (3, 0, 1), (0, -1, 1), (0, 4, 1), (0, 3, 2),
                     (1, 0, 0), (1, 0, (1 << 20)+1), (0, 2**64-1, 1), (False, 0, 1)]:
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.store.read(*args)

    def test_paths(self):
        for path in ("../bad", "B.bin:stream", "bad\\path", "data/NUL.txt", "B.bin.", "b.BIN"):
            self.record(0, path)
            with self.subTest(path=path), self.assertRaises(ValueError):
                host.Store(self.root)
        with self.assertRaises(ValueError):
            self.store.write_index(self.root / "B.bin")
        self.assertEqual((self.root / "B.bin").read_bytes(), b"abcd")

    def test_changed_or_replaced(self):
        path = self.root / "B.bin"
        replacement = self.folder / "replacement"
        replacement.write_bytes(b"fake")
        original = path.stat()
        os.utime(replacement, ns=(original.st_atime_ns, original.st_mtime_ns))
        replacement.replace(path)
        with self.assertRaises(OSError):
            self.store.read(0, 0, 1)
        self.assertNotEqual(self.store.snapshot, host.Store(self.root).snapshot)
        path.write_bytes(b"short")
        with self.assertRaises(ValueError):
            host.Store(self.root)

    def test_hard_link(self):
        path = self.root / "B.bin"
        os.link(path, self.folder / "alias")
        with self.assertRaises(ValueError):
            host.Store(self.root)
        with self.assertRaises(ValueError):
            self.store.read(0, 0, 1)

    def test_directory_symlink(self):
        def link(dest, src):
            if os.name == "nt":
                import _winapi
                _winapi.CreateJunction(str(src), str(dest))
            else:
                dest.symlink_to(src, target_is_directory=True)

        alias = self.folder / "alias"
        link(alias, self.root)
        with self.assertRaises(ValueError):
            host.Store(alias)
        with self.assertRaises(ValueError):
            self.store.write_index(alias / "new")
        data = self.root / "data"
        data.rename(self.folder / "moved")
        link(data, self.folder / "moved")
        with self.assertRaises(ValueError):
            host.Store(self.root)
        with self.assertRaises(ValueError):
            self.store.read(1, 0, 1)

    def test_client_cap_and_exception_cleanup(self):
        with self.assertRaisesRegex(RuntimeError, "test exit"):
            with host.serve(self.store, self.token) as server:
                for _ in range(host.MAX_CLIENTS):
                    client = self.connect(server)
                    self.addCleanup(client.close)
                    client.sendall(self.request())
                    self.assertEqual(response(client), (0, b"bc"))
                with self.connect(server) as excess:
                    self.assertEqual(excess.recv(1), b"")
                raise RuntimeError("test exit")
        self.assertFalse(server.clients)
        self.assertFalse(server._token)

    def test_persistent_fragmented_and_pipelined(self):
        with host.serve(self.store, self.token) as server:
            self.assertEqual(server.server_address, ("127.0.0.1", server.port))
            with self.connect(server) as sock:
                a = self.request()
                sock.sendall(a[:5])
                sock.sendall(a[5:] + self.request(1, 1, 1 << 20))
                self.assertEqual(response(sock), (0, b"bc"))
                self.assertEqual(response(sock), (0, self.blob[1:(1 << 20)+1]))
        self.assertEqual((server.requests, server.bytes_sent), (2, (1 << 20)+2))

    def test_invalid(self):
        for token in [b"", b"x"*33, "y"*32]:
            with self.assertRaises(ValueError), host.serve(self.store, token):
                self.fail()
        with host.serve(self.store, self.token) as server:
            for args in [dict(token=b"x"*32), dict(snapshot=b"y"*32), dict(magic=b"VGR2"),
                         dict(index=3), dict(length=0), dict(length=1048577), dict(offset=2**64-1)]:
                with self.subTest(keys=list(args)), self.connect(server) as sock:
                    sock.sendall(self.request(**args))
                    status, data = response(sock)
                    self.assertNotEqual(status, 0)
                    self.assertEqual(data, b"")
            with self.connect(server) as sock:
                sock.sendall(self.request()[:-1])
                sock.shutdown(socket.SHUT_WR)
                self.assertEqual(sock.recv(1), b"")
            (self.root / "B.bin").unlink()
            with self.connect(server) as sock:
                sock.sendall(self.request())
                self.assertEqual(response(sock), (2, b""))

    def test_concurrent_reads_and_clean_exit(self):
        def worker(id):
            with self.connect(server) as sock:
                for i in range(12):
                    offset = id * 123 + i * 65537
                    sock.sendall(self.request(1, offset, 65536))
                    self.assertEqual(response(sock), (0, self.blob[offset:offset+65536]))

        with host.serve(self.store, self.token) as server:
            idle = self.connect(server)
            self.addCleanup(idle.close)
            idle.sendall(self.request())
            self.assertEqual(response(idle), (0, b"bc"))
            with ThreadPoolExecutor(max_workers=4) as pool:
                list(pool.map(worker, range(4)))
            before = time.monotonic()
        self.assertLess(time.monotonic() - before, 2)
        self.assertFalse(server.clients)
        self.assertEqual(idle.recv(1), b"")


if __name__ == "__main__":
    unittest.main()
