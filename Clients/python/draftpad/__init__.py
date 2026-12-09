"""draftpad: drive a draftpad drawing from Python.

The client speaks the server protocol (JSON-RPC 2.0, one message per
line), either to a dpserver it starts (over its stdin and stdout) or to
a running one through its local socket. Commands are methods named like
the API: client.feature.create(type="point", params=[0, 0]) runs
"feature.create". Parameters are given as keyword arguments, or as one
dict for names that are not Python identifiers.

    from draftpad import Client
    with Client.start() as dp:
        dp.geometry.polyline(start=[0, 0], close=True,
                             elements=[{"to": [20, 0]}, {"to": [20, 20]}])
        dp.document.save(path="square.json")

Only the Python standard library is used.
"""

from __future__ import annotations

# @impl 0f87-6b19-a31b-6838

import itertools
import json
import os
import socket
import ssl
import subprocess
from typing import Any, Callable, Optional

__all__ = ["Client", "DraftpadError"]


class DraftpadError(Exception):
    """A command failed. code is the API's error code, such as
    "no-lease" or "has-dependents"; details what the server added."""

    def __init__(self, code: str, message: str, details: Any = None):
        super().__init__(f"{code}: {message}")
        self.code = code
        self.message = message
        self.details = details


class _Group:
    """client.feature: the commands of one group."""

    def __init__(self, client: "Client", name: str):
        self._client = client
        self._name = name

    def __getattr__(self, command: str) -> Callable[..., Any]:
        if command.startswith("_"):
            raise AttributeError(command)
        method = f"{self._name}.{command}"

        def call(args: Optional[dict] = None, /, **kwargs: Any) -> Any:
            return self._client.call(method, {**(args or {}), **kwargs})

        call.__name__ = method
        return call


class Client:
    """A connection to a draftpad server: one client, with its own lease
    and branch."""

    def __init__(self, reader, writer, closer: Callable[[], None]):
        self._reader = reader
        self._writer = writer
        self._closer = closer
        self._ids = itertools.count(1)
        self.notifications: list[dict] = []
        """Notifications received and not yet taken (lease.granted,
        lease.expired, drawing.changed), oldest first."""
        self.on_notification: Optional[Callable[[dict], None]] = None
        """Called with each notification as it arrives, if set."""

    @classmethod
    def start(cls, server: str = "dpserver", *args: str,
              drawing: Optional[str] = None) -> "Client":
        """Starts a dpserver of its own and talks to it over stdio.
        server is its path (or name on PATH); args are more options."""
        command = [server, *args] + ([drawing] if drawing else [])
        proc = subprocess.Popen(command, stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, text=True,
                                encoding="utf-8", bufsize=1)

        def close() -> None:
            if proc.stdin and not proc.stdin.closed:
                proc.stdin.close()
            proc.wait(timeout=10)
            if proc.stdout:
                proc.stdout.close()

        return cls(proc.stdout, proc.stdin, close)

    @classmethod
    def connect(cls, path: Optional[str] = None) -> "Client":
        """Connects to a running server's local socket. Without a path,
        to the only server of this user in the default directory."""
        if path is None:
            path = _default_socket()
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.connect(path)
        stream = sock.makefile("rw", encoding="utf-8", newline="\n")

        def close() -> None:
            stream.close()
            sock.close()

        return cls(stream, stream, close)

    @classmethod
    def connect_tls(cls, host: str, port: int, token: str,
                    cafile: Optional[str] = None) -> "Client":
        """Connects to a server's network access, over TLS, and
        authenticates with its token. cafile is the certificate to trust
        (a self-signed server's own); without it, the system's.
        Raises DraftpadError "unauthorized" for a wrong token."""
        context = ssl.create_default_context(cafile=cafile)
        raw = socket.create_connection((host, port))
        sock = context.wrap_socket(raw, server_hostname=host)
        stream = sock.makefile("rw", encoding="utf-8", newline="\n")

        def close() -> None:
            stream.close()
            sock.close()

        client = cls(stream, stream, close)
        try:
            client.call("session.authenticate", {"token": token})
        except BaseException:
            client.close()
            raise
        return client

    def __enter__(self) -> "Client":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    def close(self) -> None:
        """Ends the connection; the server forgets this client's lease
        and branch."""
        self._closer()

    def __getattr__(self, group: str) -> _Group:
        if group.startswith("_"):
            raise AttributeError(group)
        return _Group(self, group)

    def call(self, method: str, params: Optional[dict] = None) -> Any:
        """Runs a command and returns its result.
        Raises DraftpadError when it fails."""
        ident = next(self._ids)
        message = {"jsonrpc": "2.0", "id": ident, "method": method,
                   "params": params or {}}
        self._writer.write(json.dumps(message) + "\n")
        self._writer.flush()
        while True:
            line = self._reader.readline()
            if not line:
                raise ConnectionError("the server closed the connection")
            reply = json.loads(line)
            if "id" not in reply:
                self._notify(reply)
                continue
            if reply["id"] != ident:
                continue
            if "error" in reply:
                error = reply["error"]
                data = error.get("data") or {}
                raise DraftpadError(data.get("code", "error"),
                                    error.get("message", ""),
                                    data.get("details"))
            return reply["result"]

    def take_notifications(self) -> list[dict]:
        """The notifications received so far, which are then forgotten."""
        taken, self.notifications = self.notifications, []
        return taken

    def run_lua(self, code: str) -> Any:
        """Runs a Lua script as one undoable change; returns its result
        (what it printed is in the full reply of script.run)."""
        return self.call("script.run", {"code": code})["result"]

    def _notify(self, message: dict) -> None:
        self.notifications.append(message)
        if self.on_notification:
            self.on_notification(message)


def _default_socket() -> str:
    base = os.environ.get("TMPDIR") or "/tmp"
    folder = os.path.join(base, f"draftpad-{os.geteuid()}")
    sockets = [s for s in os.listdir(folder) if s.endswith(".sock")]
    if len(sockets) != 1:
        raise ConnectionError(
            f"{len(sockets)} servers in {folder}: give the socket's path")
    return os.path.join(folder, sockets[0])
