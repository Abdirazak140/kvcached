import concurrent.futures
import pathlib
import signal
import socket
import subprocess
import time
import unittest


ROOT = pathlib.Path(__file__).resolve().parent.parent


class ServerTests(unittest.TestCase):
    def setUp(self):
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            self.port = listener.getsockname()[1]

        self.process = subprocess.Popen(
            [str(ROOT / "kvcached"), str(self.port), "64", "4"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.addCleanup(self.stop_server)
        deadline = time.monotonic() + 5

        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                self.fail(self.process.communicate()[1])
            try:
                with self.connect():
                    return
            except OSError:
                time.sleep(0.01)

        self.fail("Server did not start")

    def stop_server(self):
        if self.process.poll() is None:
            self.process.send_signal(signal.SIGTERM)
        try:
            self.process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.communicate()
            self.fail("Server did not shut down")
        self.assertEqual(self.process.returncode, 0)

    def connect(self):
        return socket.create_connection(("127.0.0.1", self.port), timeout=3)

    def receive(self, client):
        result = bytearray()
        while True:
            chunk = client.recv(4096)
            if not chunk:
                return bytes(result)
            result.extend(chunk)

    def query(self, query):
        with self.connect() as client:
            client.sendall(query)
            return self.receive(client)

    def test_commands(self):
        self.assertEqual(self.query(b"SET x hello world\n"), b"Success\n")
        self.assertEqual(self.query(b"GET x\r\n"), b"hello world\n")
        self.assertEqual(self.query(b"SET x updated\n"), b"Success\n")
        self.assertEqual(self.query(b"GET x\n"), b"updated\n")
        self.assertEqual(self.query(b"DELETE x\n"), b"Success\n")
        self.assertEqual(self.query(b"GET x\n"), b"Failed to get\n")
        self.assertEqual(self.query(b"DELETE x\n"), b"Failed to delete\n")

    def test_invalid_commands(self):
        for query in [b"\n", b"GET\n", b"SET x\n", b"GET x y\n", b"DELETE\n",
                      b"DELETE x y\n", b"NO x\n", b"GET x\0y\n"]:
            with self.subTest(query=query):
                self.assertEqual(self.query(query), b"Invalid command\n")

    def test_fragmented_request(self):
        with self.connect() as client:
            for chunk in [b"SE", b"T frag", b"mented hello", b" world\r", b"\n"]:
                client.sendall(chunk)
                time.sleep(0.01)
            self.assertEqual(self.receive(client), b"Success\n")
        self.assertEqual(self.query(b"GET fragmented\n"), b"hello world\n")

    def test_half_closed_request(self):
        with self.connect() as client:
            client.sendall(b"SET half closed")
            client.shutdown(socket.SHUT_WR)
            self.assertEqual(self.receive(client), b"Success\n")
        self.assertEqual(self.query(b"GET half\n"), b"closed\n")

    def test_idle_clients(self):
        clients = [self.connect() for _ in range(12)]
        try:
            self.assertEqual(self.query(b"SET active yes\n"), b"Success\n")
            self.assertEqual(self.query(b"GET active\n"), b"yes\n")
        finally:
            for client in clients:
                client.close()

    def test_incomplete_request_timeout(self):
        with self.connect() as client:
            client.settimeout(7)
            client.sendall(b"SET incomplete")
            self.assertEqual(client.recv(1), b"")
        self.assertEqual(self.query(b"SET active yes\n"), b"Success\n")

    def test_concurrent_clients(self):
        def work(index):
            key = str(index).encode()
            self.assertEqual(self.query(b"SET " + key + b" value\n"), b"Success\n")
            self.assertEqual(self.query(b"GET " + key + b"\n"), b"value\n")
            self.assertEqual(self.query(b"DELETE " + key + b"\n"), b"Success\n")

        with concurrent.futures.ThreadPoolExecutor(max_workers=16) as workers:
            list(workers.map(work, range(200)))

    def test_large_value(self):
        value = b"v" * (65536 - len(b"SET large "))
        self.assertEqual(self.query(b"SET large " + value + b"\n"), b"Success\n")
        self.assertEqual(self.query(b"GET large\n"), value + b"\n")
        self.assertEqual(self.query(b"SET oversized " + b"v" * 65536 + b"\n"), b"Command too large\n")
        self.assertEqual(self.query(b"GET oversized\n"), b"Failed to get\n")

    def test_lru_eviction(self):
        for index in range(64):
            self.assertEqual(self.query(f"SET {index} value\n".encode()), b"Success\n")
        self.assertEqual(self.query(b"GET 0\n"), b"value\n")
        self.assertEqual(self.query(b"SET new value\n"), b"Success\n")
        self.assertEqual(self.query(b"GET 1\n"), b"Failed to get\n")
        self.assertEqual(self.query(b"GET 0\n"), b"value\n")

    def test_disconnects(self):
        for _ in range(30):
            with self.connect() as client:
                client.sendall(b"SET disconnected value\n")
        self.assertEqual(self.query(b"SET alive yes\n"), b"Success\n")

    def test_shutdown_with_idle_client(self):
        with self.connect():
            self.process.send_signal(signal.SIGINT)
            self.process.wait(timeout=3)
            self.assertEqual(self.process.returncode, 0)

    def test_port_in_use(self):
        result = subprocess.run(
            [str(ROOT / "kvcached"), str(self.port)],
            capture_output=True,
            text=True,
            timeout=3,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Failed to bind socket", result.stderr)

    def test_invalid_arguments(self):
        for args in [["0"], ["65536"], ["abc"], ["5050", "-1"],
                     ["5050", "1", "0"], ["5050", "1", "257"], ["1", "2", "3", "4"]]:
            result = subprocess.run(
                [str(ROOT / "kvcached"), *args], capture_output=True, text=True, timeout=3
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Usage:", result.stderr)


if __name__ == "__main__":
    unittest.main()
