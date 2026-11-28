import http.client
from pathlib import Path
import sys
import threading
import unittest

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
import wormnet_server


class WormnetHostingTests(unittest.TestCase):
    def setUp(self):
        self.state = wormnet_server.WormnetState()
        handler = wormnet_server._make_http_handler(self.state)
        handler.log_message = lambda *args: None
        self.server = wormnet_server._ThreadedHTTPServer(("127.0.0.1", 0), handler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self.stop_server)

    def stop_server(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()

    def request(self, query):
        conn = http.client.HTTPConnection(*self.server.server_address, timeout=3)
        self.addCleanup(conn.close)
        conn.request("GET", "/wormageddonweb/" + query)
        response = conn.getresponse()
        return response.status, response.headers, response.read()

    def test_create_returns_game_id_in_header_and_preserves_channel(self):
        status, headers, body = self.request(
            "Game.asp?Cmd=Create&Name=HostCheck&Nick=Player&Chan=Intermediate&Pwd=1"
        )
        self.assertEqual(status, 200)
        # Guest 0046d1f0 reads headers, takes the ID at line offset 13,
        # and stops interpreting response fields at the blank line.
        line = "SetGameId: " + headers["SetGameId"]
        self.assertEqual(line[13:], "1")
        self.assertNotIn(b"SetGameId:", body)
        game = self.state.list_games("Intermediate")[0]
        self.assertEqual((game.name, game.pwd, game.game_id), ("HostCheck", 1, 1))
        _, _, listing = self.request("GameList.asp?Chan=Intermediate")
        self.assertIn(b"HostCheck", listing)
        _, _, other = self.request("GameList.asp?Channel=AnythingGoes")
        self.assertNotIn(b"HostCheck", other)

    def test_close_accepts_echoed_id_after_ninth_game(self):
        for endpoint in ("Game.asp?Cmd=Close&", "CloseGame.asp?"):
            with self.subTest(endpoint=endpoint):
                self.state.next_game_id = 16
                _, headers, _ = self.request(
                    "Game.asp?Cmd=Create&Name=CloseCheck&Nick=Player&Chan=Intermediate&HostIP=10.0.0.2"
                )
                token = headers["SetGameId"][2:]
                self.assertEqual(token, "10")
                self.request(endpoint + "GameID=" + token)
                self.assertEqual(self.state.list_games(), [])

    def test_existing_channel_parameter_remains_supported(self):
        self.request("Game.asp?Cmd=Create&Name=AliasCheck&Channel=RoperHeaven")
        self.assertEqual(self.state.list_games("RoperHeaven")[0].name, "AliasCheck")


if __name__ == "__main__":
    unittest.main()
