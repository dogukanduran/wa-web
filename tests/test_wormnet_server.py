import http.client
from pathlib import Path
import sys
import socket
import struct
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
import wormnet_server
import serve_web


class WormnetHostingTests(unittest.TestCase):
    def setUp(self):
        self.state = wormnet_server.WormnetState()
        self.relay_ip = None
        handler = wormnet_server._make_http_handler(self.state, lambda peer: self.relay_ip)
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

    def test_relay_identity_replaces_placeholder_host_address(self):
        self.relay_ip = "10.0.0.7"
        self.request("Game.asp?Cmd=Create&Name=RelayCheck&Chan=Intermediate&HostIP=recomp")
        self.assertEqual(self.state.list_games()[0].host_ip, "10.0.0.7")
        _, _, listing = self.request("GameList.asp?Channel=Intermediate")
        self.assertIn(b"10.0.0.7", listing)
        self.assertNotIn(b"recomp", listing)


class RelayIdentityTests(unittest.TestCase):
    def test_virtual_tcp_accept_and_bidirectional_data_do_not_deadlock(self):
        relay = serve_web.net_relay
        hub = relay._RelayHub()
        with patch.object(relay, "HUB", hub):
            serve_web.configure_relay()
        host, guest = hub.alloc_client(None), hub.alloc_client(None)
        host_packets, guest_packets = [], []
        host.send_packet = host_packets.append
        guest.send_packet = guest_packets.append
        host.handle_packet(struct.pack("!BIBHBB", relay.OP_OPEN_BIND, 100, 6, 17011, 0, 0))
        host.handle_packet(struct.pack("!BIH", relay.OP_LISTEN, 100, 4))
        guest.handle_packet(struct.pack("!BIBHBB", relay.OP_OPEN_BIND, 200, 6, 0, 0, 0))
        connect = threading.Thread(target=guest._handle_connect,
                                   args=(200, host.ip, 17011), daemon=True)
        connect.start()
        connect.join(timeout=2)
        self.assertFalse(connect.is_alive(), "virtual connect deadlocked allocating accepted socket")
        op, listen_sid, child_sid, peer_ip, _ = struct.unpack("!BIIIH", host_packets[0])
        self.assertEqual((op, listen_sid, peer_ip), (relay.OP_ACCEPT, 100, guest.ip))
        self.assertEqual(struct.unpack("!BIIIH", guest_packets[0])[:3],
                         (relay.OP_CONNECT_RESULT, 200, 0))
        guest.handle_packet(struct.pack("!BI", relay.OP_SEND, 200) + b"guest-to-host")
        self.assertEqual(host_packets[-1], struct.pack("!BI", relay.OP_RECV, child_sid) + b"guest-to-host")
        host.handle_packet(struct.pack("!BI", relay.OP_SEND, child_sid) + b"host-to-guest")
        self.assertEqual(guest_packets[-1], struct.pack("!BI", relay.OP_RECV, 200) + b"host-to-guest")

    def test_distinguishes_loopback_peers_and_tolerates_closed_socket(self):
        first, second, closed = (socket.socket() for _ in range(3))
        for sock in (first, second, closed):
            self.addCleanup(sock.close)
            sock.bind(("127.0.0.1", 0))
        closed.close()
        hub = SimpleNamespace(lock=threading.Lock(), clients={
            1: SimpleNamespace(ip=0x0a000007, sockets={
                1: {"ext_sock": closed}, 2: {"ext_sock": first}}),
            2: SimpleNamespace(ip=0x0a000008, sockets={1: {"ext_sock": second}}),
        })
        with patch.object(serve_web.net_relay, "HUB", hub):
            self.assertEqual(serve_web.relay_client_ip(first.getsockname()), "10.0.0.7")
            self.assertEqual(serve_web.relay_client_ip(second.getsockname()), "10.0.0.8")
            self.assertIsNone(serve_web.relay_client_ip(("127.0.0.1", 0)))

    def test_entering_host_room_does_not_remove_listing_on_irc_departure(self):
        state = wormnet_server.WormnetState()
        game = state.create_game("JoinCheck", "Player", "10.0.0.7", "Intermediate")
        server = wormnet_server.WormnetIRCServer(state)
        sock, peer = socket.socketpair()
        self.addCleanup(sock.close)
        self.addCleanup(peer.close)
        client = wormnet_server.IrcClient(sock=sock, addr=("127.0.0.1", 1234), nick="Player")
        server.clients["player"] = client
        server._disconnect(client)
        self.assertEqual(state.list_games("Intermediate"), [game])
        state.close_game(game_id=game.game_id)
        self.assertEqual(state.list_games(), [])

    def test_closing_a_tab_removes_its_hosted_room(self):
        # A closed or reloaded tab never sends WormNET's Close, so serve_web
        # drops the host's rooms when its relay WebSocket ends.
        relay = serve_web.net_relay
        hub = relay._RelayHub()
        state = wormnet_server.WormnetState()
        hub.on_disconnect.append(lambda ip: state.close_game(host_ip=ip))
        server_side, browser_side = socket.socketpair()
        self.addCleanup(browser_side.close)
        handler = SimpleNamespace(
            headers={"Sec-WebSocket-Key": "dGhlIHNhbXBsZSBub25jZQ=="},
            connection=server_side,
            send_response=lambda *a: None, send_header=lambda *a: None,
            end_headers=lambda: None, send_error=lambda *a: None,
            close_connection=False)
        with patch.object(relay, "HUB", hub):
            serve = threading.Thread(target=relay.handle_websocket, args=(handler,), daemon=True)
            serve.start()
            for _ in range(100):
                if hub.clients:
                    break
                threading.Event().wait(0.01)
            host_ip = relay.ip_to_str(next(iter(hub.clients)))
            state.create_game("TabRoom", "Player", host_ip, "Intermediate")
            other = state.create_game("OtherRoom", "Other", "10.0.0.99", "Intermediate")
            browser_side.shutdown(socket.SHUT_RDWR)
            serve.join(timeout=3)
        self.assertFalse(serve.is_alive())
        self.assertEqual(state.list_games("Intermediate"), [other])


if __name__ == "__main__":
    unittest.main()
