"""Minimal AssetRipper HTTP client: Content-Length, chunked, error and Connection: close responses."""
import socket
import sys
import threading
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import assetripper_client as ac  # noqa: E402

REPLIES = [b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Type: x\r\n\r\nhello',
           b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n4;ext=1\r\ndefg\r\n0\r\nX-T: 1\r\n\r\n',
           b'HTTP/1.1 404 Not Found\r\nContent-Length: 2\r\n\r\nno',
           b'HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 3\r\n\r\nend']


class ClientTests(unittest.TestCase):
    def test_responses_on_one_kept_alive_connection(self):
        replies = list(REPLIES)
        server = socket.socket()
        server.bind(('127.0.0.1', 0))
        server.listen()
        self.addCleanup(server.close)

        def serve():
            connection, _ = server.accept()
            stream = connection.makefile('rb')
            while replies:
                if not stream.readline():
                    break
                while stream.readline() not in (b'\r\n', b''):
                    pass
                reply = replies.pop(0)
                connection.sendall(reply)
                if b'close' in reply:
                    break
            connection.close()

        threading.Thread(target=serve, daemon=True).start()
        client = ac.Client(server.getsockname()[1])
        self.assertEqual(client.request('/a', x='1'), b'hello')
        self.assertEqual(client.request('/b'), b'abcdefg')
        with self.assertRaises(ac.urllib.error.HTTPError) as error:
            client.request('/c')
        self.assertEqual(error.exception.code, 404)
        self.assertEqual(client.request('/d'), b'end')
        self.assertIsNone(client._local.connection)


if __name__ == '__main__':
    unittest.main()
