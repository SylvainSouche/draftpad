"""Tests of the Python client against a built dpserver.

    python3 -I Clients/python/test_client.py build/macos-arm64/bin/dpserver
"""

import json
import os
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from draftpad import Client, DraftpadError  # noqa: E402

SERVER = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "dpserver"
ON_WINDOWS = sys.platform in ("win32", "cygwin")
NEEDS_SOCKETS = unittest.skipIf(
    ON_WINDOWS, "the server has no sockets on Windows yet")


def native(path):
    """The path as the server knows it, when Python is Cygwin's."""
    if sys.platform != "cygwin":
        return path
    return subprocess.run(["cygpath", "-m", path], check=True, text=True,
                          capture_output=True).stdout.strip()


class ClientTest(unittest.TestCase):
    def test_stdio(self):
        with Client.start(SERVER) as dp:
            r = dp.geometry.polyline(
                start=[0, 0], close=True,
                elements=[{"to": [20, 0]}, {"to": [20, 20]}])
            self.assertEqual(len(r["created"]), 3)
            line = dp.feature.get(id=r["created"][0]["id"])
            self.assertEqual(line["vertices"]["end"], [20.0, 0.0])
            with self.assertRaises(DraftpadError) as e:
                dp.feature.get(id="Nope")
            self.assertEqual(e.exception.code, "unknown-feature")
            self.assertEqual(dp.run_lua("return #dp.feature.list{}"), 6)
            dp.edit.undo()  # the polyline
            self.assertEqual(len(dp.feature.list()), 0)

    @NEEDS_SOCKETS
    def test_socket_and_notifications(self):
        folder = tempfile.mkdtemp()
        os.chmod(folder, 0o700)
        path = os.path.join(folder, "s.sock")
        server = subprocess.Popen([SERVER, "--socket", path, "--no-stdio"],
                                  stderr=subprocess.DEVNULL)
        try:
            for _ in range(50):
                if os.path.exists(path):
                    break
                time.sleep(0.05)
            with Client.connect(path) as gui, Client.connect(path) as agent:
                gui.feature.create(type="point", name="P")
                self.assertFalse(
                    agent.lease.request({"class": "servant"})["granted"])
                gui.lease.release()
                agent.lease.status()  # reads the notifications on the way
                methods = [n["method"] for n in agent.take_notifications()]
                self.assertIn("drawing.changed", methods)
                self.assertIn("lease.granted", methods)
                with self.assertRaises(DraftpadError) as e:
                    gui.feature.create(type="point")
                self.assertEqual(e.exception.code, "no-lease")
        finally:
            server.terminate()
            server.wait(timeout=5)
            os.rmdir(folder)

    def run_server(self, *args, **options):
        return subprocess.run([SERVER, *args], capture_output=True,
                              text=True, timeout=10, **options)

    def test_command_line(self):
        self.assertIn("usage: dpserver", self.run_server("--help").stderr)
        for wrong in (["--nonsense"], ["--tcp", "127.0.0.1:0"],
                      ["--socket"], ["--lease-seconds", "abc"],
                      ["--lease-seconds", "0"], ["--lease-seconds", "5x"],
                      ["--lease-extensions", "-1"],
                      ["--lease-extensions", "1.5"]):
            self.assertEqual(self.run_server(*wrong).returncode, 2, wrong)
        with tempfile.TemporaryDirectory() as folder:
            script = os.path.join(folder, "draw.lua")
            drawing = os.path.join(folder, "d.json")
            script_arg, drawing_arg = native(script), native(drawing)
            missing = self.run_server("--run", script_arg)
            self.assertEqual(missing.returncode, 1)
            with open(script, "w", encoding="utf-8") as f:
                f.write("dp.feature.create{type = 'point', name = 'P'}\n"
                        f"dp.document.save{{path = [[{drawing_arg}]]}}\n"
                        "print('drawn')\nreturn 7\n")
            made = self.run_server("--run", script_arg)
            self.assertEqual((made.returncode, made.stdout),
                             (0, "drawn\n7\n"))
            with open(script, "w", encoding="utf-8") as f:
                f.write("return dp.feature.get{id = 'P'}.name")
            read = self.run_server("--run", script_arg,
                                   drawing_arg)
            self.assertEqual(read.stdout, '"P"\n')
            broken = os.path.join(folder, "broken.json")
            with open(broken, "w", encoding="utf-8") as f:
                f.write('{"format": 1}')
            refused = self.run_server("--run", script_arg, native(broken))
            self.assertEqual(refused.returncode, 1)
            self.assertIn("not a draftpad drawing", refused.stderr)
            with open(script, "w", encoding="utf-8") as f:
                f.write("dp.feature.get{id = 'Q'}")
            failed = self.run_server("--run", script_arg,
                                   drawing_arg)
            self.assertEqual(failed.returncode, 1)
            self.assertIn("unknown-feature", failed.stderr)

    def test_deep_message(self):
        """A message nested without end is refused, the next answered."""
        deep = "[" * 200000 + "]" * 200000
        ask = '{"jsonrpc": "2.0", "id": 7, "method": "document.info"}'
        served = self.run_server(input=f"{deep}\n{ask}\n")
        self.assertEqual(served.returncode, 0)
        refused, answered = map(json.loads, served.stdout.splitlines())
        self.assertEqual(refused["error"]["code"], -32700)
        self.assertEqual(answered["id"], 7)

    def strangers(self, port, ctx):
        """What clients do that never give the token."""
        import socket

        def joined():
            return ctx.wrap_socket(
                socket.create_connection(("127.0.0.1", port), timeout=20),
                server_hostname="127.0.0.1")

        def ended(s):
            try:
                while s.recv(65536):
                    pass
            except TimeoutError:
                return False
            except OSError:
                pass
            return True

        with joined() as s:  # nested without end
            s.sendall(b"[" * 4000 + b"\n")
            self.assertIn(b"unauthorized", s.recv(65536))
        with joined() as s:  # a message too long for what is asked
            try:
                for _ in range(64):
                    s.sendall(b"x" * 65536)
            except OSError:
                pass
            self.assertTrue(ended(s))
        # Many that say nothing: the first go to make room, all in time.
        began = time.monotonic()
        idle = [joined() for _ in range(40)]
        try:
            self.assertTrue(ended(idle[0]))
            self.assertLess(time.monotonic() - began, 5)
            self.assertTrue(ended(idle[-1]))
            self.assertLess(time.monotonic() - began, 15)
        finally:
            for s in idle:
                s.close()

    @NEEDS_SOCKETS
    def test_connect(self):
        """What an MCP client that only speaks on pipes does."""
        folder = tempfile.mkdtemp()
        os.chmod(folder, 0o700)
        path = os.path.join(folder, "s.sock")
        self.assertEqual(self.run_server("--connect", path).returncode, 1)
        server = subprocess.Popen([SERVER, "--socket", path, "--no-stdio"],
                                  stderr=subprocess.DEVNULL)
        try:
            for _ in range(50):
                if os.path.exists(path):
                    break
                time.sleep(0.05)
            asked = [{"method": "initialize",
                      "params": {"protocolVersion": "2025-06-18"}},
                     {"method": "tools/call",
                      "params": {"name": "feature_create",
                                 "arguments": {"type": "point",
                                               "name": "P"}}}]
            lines = "".join(
                json.dumps({"jsonrpc": "2.0", "id": i, **request}) + "\n"
                for i, request in enumerate(asked))
            relayed = self.run_server("--connect", path, input=lines)
            self.assertEqual(relayed.returncode, 0, relayed.stderr)
            replies = [r for r in map(json.loads,
                                      relayed.stdout.splitlines())
                       if "id" in r]
            self.assertEqual(replies[0]["result"]["serverInfo"]["name"],
                             "draftpad")
            self.assertFalse(replies[1]["result"].get("isError", False))
            with Client.connect(path) as dp:
                self.assertEqual(dp.feature.get(id="P")["name"], "P")
        finally:
            server.terminate()
            server.wait(timeout=5)
            os.rmdir(folder)

    @NEEDS_SOCKETS
    def test_network_tls(self):
        folder = tempfile.mkdtemp()
        cert = os.path.join(folder, "cert.pem")
        key = os.path.join(folder, "key.pem")
        token_file = os.path.join(folder, "token")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048",
                        "-nodes", "-keyout", key, "-out", cert, "-days",
                        "1", "-subj", "/CN=localhost",
                        "-addext", "subjectAltName=IP:127.0.0.1"],
                       check=True, capture_output=True)
        token = "s3cret-token-0123456789"
        with open(token_file, "w") as f:
            f.write(token + "\n")
        os.chmod(token_file, 0o644)
        bad = subprocess.run([SERVER, "--no-stdio", "--tcp", "127.0.0.1:0",
                              "--tls-cert", cert, "--tls-key", key,
                              "--token-file", token_file],
                             capture_output=True, text=True, timeout=10)
        self.assertEqual(bad.returncode, 1)  # a token open to others
        self.assertIn("closed to others", bad.stderr)
        os.chmod(token_file, 0o600)
        server = subprocess.Popen(
            [SERVER, "--no-stdio", "--tcp", "127.0.0.1:0", "--tls-cert",
             cert, "--tls-key", key, "--token-file", token_file],
            stderr=subprocess.PIPE, text=True)
        try:
            port = None
            for line in server.stderr:
                if "(TLS)" in line:
                    port = int(line.split(":")[-1].split()[0])
                    break
            self.assertIsNotNone(port)
            with Client.connect_tls("127.0.0.1", port, token,
                                    cafile=cert) as dp:
                dp.feature.create(type="point", name="P", params=[1, 2])
                self.assertEqual(dp.feature.get(id="P")["params"],
                                 [1.0, 2.0])
            with self.assertRaises(DraftpadError) as e:
                Client.connect_tls("127.0.0.1", port, "wrong-token-000000",
                                   cafile=cert)
            self.assertEqual(e.exception.code, "unauthorized")
            # A command before authenticating is refused, and ends it.
            import socket, ssl, json as js
            ctx = ssl.create_default_context(cafile=cert)
            with ctx.wrap_socket(socket.create_connection(("127.0.0.1",
                                                           port)),
                                 server_hostname="127.0.0.1") as s:
                s.sendall(b'{"jsonrpc":"2.0","id":1,'
                          b'"method":"feature.list"}\n')
                with s.makefile() as f:
                    reply = js.loads(f.readline())
                self.assertEqual(reply["error"]["data"]["code"],
                                 "unauthorized")
                # A browser's request (HTTP, with an Origin) is refused.
            with ctx.wrap_socket(socket.create_connection(("127.0.0.1",
                                                           port)),
                                 server_hostname="127.0.0.1") as s:
                s.sendall(b"POST / HTTP/1.1\r\nOrigin: http://evil\r\n"
                          b"\r\n")
                with s.makefile("rb") as f:
                    self.assertTrue(f.readline().startswith(b"HTTP/1.1 403"))
            # One that has the token stays, whatever strangers do.
            with Client.connect_tls("127.0.0.1", port, token,
                                    cafile=cert) as dp:
                self.strangers(port, ctx)
                self.assertEqual(dp.feature.get(id="P")["name"], "P")
            # Without TLS, nothing gets through.
            with socket.create_connection(("127.0.0.1", port)) as s:
                s.sendall(b'{"jsonrpc":"2.0","id":1,'
                          b'"method":"feature.list"}\n')
                s.settimeout(5)
                try:
                    data = s.recv(100)
                except (ConnectionResetError, TimeoutError):
                    data = b""
                self.assertNotIn(b"result", data)
        finally:
            server.terminate()
            server.wait(timeout=5)
            server.stderr.close()
            for f in (cert, key, token_file):
                os.remove(f)
            os.rmdir(folder)


if __name__ == "__main__":
    unittest.main()
