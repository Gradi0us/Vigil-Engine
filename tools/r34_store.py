"""Read-only local PC range server for a previously verified R33 game tree.

Call r33_pc_manifest.run separately to check the contents. Store snapshots
manifest digests and file identities and checks for changes during transport.
It deliberately avoids rehashing multi-GiB files on the interactive read path.
Only use through a private USB tunnel with a fresh secrets.token_bytes(32).
"""
from contextlib import contextmanager
import hashlib
import hmac
import os
from pathlib import Path, PureWindowsPath
import socket
import socketserver
import stat
import struct
import tempfile
import threading
import time

if __package__:
    from . import r33_pc_manifest as manifest
else:
    import r33_pc_manifest as manifest


MAX_READ = 1 << 20
MAX_CLIENTS = 8
REQUEST = struct.Struct("<4s32s32sIQI")
RESPONSE = struct.Struct("<4sII")
_HEADER = struct.Struct("<4s32sI")
_ENTRY = struct.Struct("<QH")


def _directory(path):
    path = Path(path)
    if path.drive.startswith("\\\\") or ".." in path.parts:
        raise ValueError("expected local directory")
    path = path.absolute()
    for part in (*reversed(path.parents), path):
        st = part.lstat()
        if (not stat.S_ISDIR(st.st_mode) or
                getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
            raise ValueError("expected unlinked directory")
    return path.resolve(strict=True)


def _stamp(st):
    if not stat.S_ISREG(st.st_mode) or st.st_nlink != 1 or not st.st_ino:
        raise ValueError("expected a private regular file with stable identity")
    # Windows path and handle stat disagree about the meaning of ctime.
    return (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns,
            0 if os.name == "nt" else st.st_ctime_ns)


def _identity(root, name):
    return _stamp(manifest.checked(root, name).lstat())


def _index_stamp(root, name, directories):
    # Thousands of assets share the same deep directories. Inspect each
    # directory once while indexing, then recheck the full path on real reads.
    parts = name.split("/")
    parent = root
    for part in parts:
        if part.endswith((" ", ".")) or PureWindowsPath(part).is_reserved():
            raise ValueError("invalid Windows path")
    for part in parts[:-1]:
        parent = parent / part
        if parent not in directories:
            st = parent.lstat()
            if (not stat.S_ISDIR(st.st_mode) or
                    getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
                raise ValueError("linked directory")
            directories.add(parent)
    st = (parent / parts[-1]).lstat()
    if getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError("linked file")
    return _stamp(st)


class Store:
    """Stable zero-based manifest IDs. Requests never carry a filesystem path."""

    def __init__(self, root):
        self._root = _directory(root)
        lists = [_identity(self._root, name) for name in manifest.LISTS]
        if any(st[2] > 16 << 20 for st in lists):
            raise ValueError("oversize manifest")
        items, _ = manifest.inventory(self._root)
        if len(items) > 65536:
            raise ValueError("too many entries")
        self._rows = tuple(sorted(((n, s, md5) for _, n, s, md5 in items),
                                  key=lambda row: row[0].encode("utf8")))
        stamps = []
        directories = set()
        digest = hashlib.sha256(b"VGI1")
        records = bytearray()
        for name, size, md5 in self._rows:
            if size >= 1 << 63 or any(c in name for c in ':*?"<>|'):
                raise ValueError("invalid Windows file name or size")
            stamp = _index_stamp(self._root, name, directories)
            if stamp[2] != size:
                raise ValueError("unexpected file size")
            stamps.append(stamp)
            path = name.encode("utf8")
            entry = _ENTRY.pack(size, len(path)) + path
            records += entry
            if len(records) + _HEADER.size > 16 << 20:
                raise ValueError("oversize index")
            digest.update(entry)
            digest.update(bytes.fromhex(md5))
            digest.update(repr(stamp).encode("ascii"))
        if lists != [_identity(self._root, name) for name in manifest.LISTS]:
            raise ValueError("manifest changed")
        self._stamps = tuple(stamps)
        self._snapshot = digest.digest()
        self._index = _HEADER.pack(b"VGI1", self._snapshot, len(stamps)) + records

    @property
    def rows(self):
        return list(self._rows)

    @property
    def snapshot(self):
        return self._snapshot

    def write_index(self, path):
        path = Path(path)
        folder = _directory(path.parent)
        if (folder.is_relative_to(self._root) or not path.name or
                path.name in (".", "..") or ":" in path.name or
                PureWindowsPath(path.name).is_reserved() or path.name.endswith((" ", "."))):
            raise ValueError("expected index outside the game")
        dest = folder / path.name
        if dest.is_symlink() or dest.resolve().is_relative_to(self._root):
            raise ValueError("invalid index destination")
        temp = tempfile.NamedTemporaryFile(dir=folder, delete=False)
        try:
            with temp as out:
                out.write(self._index)
            Path(temp.name).replace(dest)
        finally:
            Path(temp.name).unlink(missing_ok=True)

    def read(self, index, offset, length):
        if (any(type(i) is not int for i in (index, offset, length)) or
                not 0 <= index < len(self._rows) or not 1 <= length <= MAX_READ or
                not 0 <= offset <= self._rows[index][1] - length):
            raise ValueError("invalid range")
        name = self._rows[index][0]
        expected = self._stamps[index]
        file = manifest.checked(self._root, name)
        with file.open("rb", buffering=0) as src:
            if _stamp(os.fstat(src.fileno())) != expected:
                raise OSError("file changed")
            src.seek(offset)
            data = src.read(length)
            if (len(data) != length or _stamp(os.fstat(src.fileno())) != expected or
                    _stamp(file.lstat()) != expected):
                raise OSError("file changed during read")
        return data


def _request(sock, stopping):
    # Bound the entire header, even when a peer sends only one byte at a time.
    end = time.monotonic() + 15
    data = bytearray()
    while len(data) < REQUEST.size:
        remaining = end - time.monotonic()
        if remaining <= 0:
            raise TimeoutError
        if stopping.is_set():
            return None
        # Winsock shutdown() does not reliably wake a pending select().
        sock.settimeout(min(0.5, remaining))
        try:
            part = sock.recv(REQUEST.size - len(data))
        except TimeoutError:
            continue
        if not part:
            return None
        data += part
    return REQUEST.unpack(data)


class _Reader(socketserver.BaseRequestHandler):
    def handle(self):
        server, sock = self.server, self.request
        try:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            while (request := _request(sock, server.stopping)) is not None:
                magic, token, snapshot, index, offset, length = request
                sock.settimeout(5)
                if (magic != b"VGR1" or not hmac.compare_digest(token, server._token) or
                        not hmac.compare_digest(snapshot, server.store.snapshot)):
                    sock.sendall(RESPONSE.pack(b"VGD1", 1, 0))
                    return
                try:
                    data = server.store.read(index, offset, length)
                except (ValueError, OSError):
                    sock.sendall(RESPONSE.pack(b"VGD1", 2, 0))
                    return
                sock.sendall(RESPONSE.pack(b"VGD1", 0, len(data)) + data)
                with server.lock:
                    server.requests += 1
                    server.bytes_sent += len(data)
        except OSError:
            # Disconnects and timeouts only end this client.
            return


class _Host(socketserver.ThreadingMixIn, socketserver.TCPServer):
    request_queue_size = MAX_CLIENTS

    def __init__(self, store, token):
        self.store = store
        self._token = token
        self.clients = set()
        self.stopping = threading.Event()
        self.lock = threading.Lock()
        self.requests = self.bytes_sent = 0
        super().__init__(("127.0.0.1", 0), _Reader)
        self.port = self.server_address[1]

    def verify_request(self, request, client_address):
        with self.lock:
            if len(self.clients) >= MAX_CLIENTS:
                return False
            self.clients.add(request)
            return True

    def shutdown_request(self, request):
        with self.lock:
            self.clients.discard(request)
        super().shutdown_request(request)

    def disconnect(self):
        with self.lock:
            for client in self.clients:
                try:
                    client.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def server_close(self):
        super().server_close()
        self._token = b""


@contextmanager
def serve(store, token):
    """Start on IPv4 loopback, then interrupt idle clients and join all workers."""
    if not isinstance(token, bytes) or len(token) != 32:
        raise ValueError("expected 32 random bytes")
    with _Host(store, token) as server:
        thread = threading.Thread(target=server.serve_forever, args=(0.05,), name="r34-store")
        thread.start()
        try:
            yield server
        finally:
            server.stopping.set()
            server.shutdown()
            thread.join()
            server.disconnect()
