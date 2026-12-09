"""Tests of the Python client against a built dpserver.

    python3 -I Clients/python/test_client.py build/macos-arm64/bin/dpserver
"""

import os
import sys
import tempfile
import time
import subprocess
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from draftpad import Client, DraftpadError  # noqa: E402

SERVER = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "dpserver"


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


if __name__ == "__main__":
    unittest.main()
