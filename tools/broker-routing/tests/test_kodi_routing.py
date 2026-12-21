import importlib.util
import json
import os
import sys
import tempfile
import unittest
import urllib.request
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
from unittest.mock import Mock, patch

try:
    import requests
except ModuleNotFoundError:
    requests = None

ADDON_PATH = Path(__file__).resolve().parents[1] / "script.broker.routing"
sys.path.insert(0, str(ADDON_PATH))
try:
    from resources.lib import proxies_for, route_requests, route_urllib
    from resources.lib.policy import CUTVAM, DIRECT, Policy, callback_from_url, menu_entries
finally:
    sys.path.remove(str(ADDON_PATH))


class Settings:
    def __init__(self, **values):
        self.values = {
            "routes": "{}",
            "local_enabled": True,
            "local_host": "broker.example",
            "local_port": "8100",
            "regional_enabled": True,
            "regional_host": "broker.example",
            "regional_port": "8101",
        }
        self.values.update(values)

    def getSetting(self, key):
        return self.values[key]

    def getSettingBool(self, key):
        return self.values[key]

    def setSettingString(self, key, value):
        self.values[key] = value


class ConfigureTest(unittest.TestCase):
    def test_listener_choices_return_to_the_edited_row(self):
        settings = Settings()
        dialog = Mock()
        addon = {"addonid": CUTVAM, "name": "Catch-up TV & More", "path": "/cutvam"}
        other = {"addonid": "plugin.video.example", "name": "Example video"}
        bbc_module = "resources.lib.channels.uk.bbc"
        c4_module = "resources.lib.channels.uk.channel4"
        inventory = {bbc_module: {"BBC1": "BBC One"}, c4_module: {"all4": "All 4", "C4": "Channel 4"}}
        spec = importlib.util.spec_from_file_location("broker_routing_configure", ADDON_PATH / "configure.py")
        configure = importlib.util.module_from_spec(spec)
        with patch.dict(sys.modules, {name: Mock() for name in ("xbmc", "xbmcaddon", "xbmcgui", "xbmcvfs")}):
            spec.loader.exec_module(configure)
        configure.xbmcgui.Dialog.return_value = dialog
        configure.xbmcaddon.Addon.return_value = settings

        # Each step gives the dialog title, the highlighted index, and the user's selection.
        steps = [
            ("Broker routing", -1, 1),
            (addon["name"], -1, 2),
            ("UK / CHANNEL4", -1, 2),
            ("UK / CHANNEL4", 0, 3),  # Set the Channel 4 override.
            ("UK / CHANNEL4", 2, 2),  # Reopen the same override.
            ("UK / CHANNEL4", 3, -1),  # Cancel the listener chooser.
            ("UK / CHANNEL4", 2, 0),  # Move to Provider default.
            ("UK / CHANNEL4", 0, 2),  # Set the provider default.
            ("UK / CHANNEL4", 0, -1),  # Back to the CUTVAM provider list.
            (addon["name"], 2, -1),  # Back to the add-on list.
            ("Broker routing", 1, 2),
            (other["name"], 0, 1),
            ("Broker routing", 2, -1),
        ]
        dialog.select.side_effect = [selection for _, _, selection in steps]
        with patch.object(configure, "video_addons", return_value=[addon, other]), \
                patch.object(configure, "menu_entries", return_value=inventory):
            configure.main()

        self.assertEqual(
            [(call.args[0], call.kwargs["preselect"]) for call in dialog.select.call_args_list],
            [(title, focus) for title, focus, _ in steps],
        )
        self.assertEqual(dialog.select.call_args_list[4].args[1][2], "Channel 4 (C4)")
        self.assertEqual(dialog.select.call_args_list[8].args[1][0], "Provider default")
        self.assertEqual(dialog.select.call_args.args[1][2], "Example video  [Direct]")
        self.assertEqual(json.loads(settings.getSetting("routes")), {
            f"{CUTVAM}/{c4_module}/C4": "regional",
            f"{CUTVAM}/{c4_module}": "local",
            other["addonid"]: "direct",
        })
        dialog.ok.assert_not_called()


@contextmanager
def endpoint(name, redirect=None):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path.endswith("/redirect") and redirect:
                self.send_response(302)
                self.send_header("Location", redirect)
                self.end_headers()
                return
            data = (name + " " + self.path).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_CONNECT(self):
            self.send_error(502, name)

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        thread = Thread(target=server.serve_forever, kwargs={"poll_interval": 0.01})
        thread.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}"
        finally:
            server.shutdown()
            thread.join()


class PolicyTest(unittest.TestCase):
    def test_provider_and_entry_override(self):
        settings = Settings(routes="""{
          "plugin.video.catchuptvandmore": "direct",
          "plugin.video.catchuptvandmore/resources.lib.channels.uk.uktvplay": "regional",
          "plugin.video.catchuptvandmore/resources.lib.channels.uk.uktvplay/dave": "local"
        }""")
        policy = Policy(settings)
        callback = callback_from_url(
            "plugin://plugin.video.catchuptvandmore/resources/lib/channels/uk/uktvplay/get_live_url/"
        )
        self.assertEqual(policy.select(CUTVAM, callback), "http://broker.example:8101")
        self.assertEqual(policy.select(CUTVAM, callback, "dave"), "http://broker.example:8100")
        other = callback.replace("uktvplay", "uktvplay_alt")
        self.assertEqual(policy.select(CUTVAM, other), DIRECT)
        inventory = {"resources.lib.channels.uk.uktvplay": {"dave": "Dave"}}
        self.assertEqual(policy.select(CUTVAM, "menu", "dave", inventory=inventory),
                         "http://broker.example:8100")
        inventory[other] = {"dave": "Ambiguous"}
        self.assertEqual(policy.select(CUTVAM, "menu", "dave", inventory=inventory), DIRECT)
        self.assertEqual(policy.select("plugin.video.other"), "http://broker.example:8100")
        settings.values["regional_enabled"] = False
        self.assertEqual(Policy(settings).select(CUTVAM, callback), DIRECT)

    def test_inventory_does_not_execute_menu_code(self):
        with tempfile.TemporaryDirectory() as root:
            skeletons = Path(root) / "resources/lib/skeletons"
            skeletons.mkdir(parents=True)
            (skeletons / "uk_live.py").write_text(
                "raise RuntimeError('must not import')\n"
                "menu = {'C4': {'label': 'Channel 4',"
                " 'resolver': '/resources/lib/channels/uk/channel4:get_live_url'},"
                " 'dave': {'label': 'Dave',"
                " 'resolver': '/resources/lib/channels/uk/uktvplay:get_live_url'},"
                " 'allocine': {'label': 'Allociné',"
                " 'route': '/resources/lib/websites/allocine:website_root'}}\n"
            )
            self.assertEqual(menu_entries(root), {
                "resources.lib.channels.uk.channel4": {"C4": "Channel 4"},
                "resources.lib.channels.uk.uktvplay": {"dave": "Dave"},
                "resources.lib.websites.allocine": {"allocine": "Allociné"},
            })

    def test_direct_and_loopback(self):
        self.assertEqual(proxies_for(DIRECT, "https://shared.invalid"), {})
        self.assertEqual(proxies_for("http://broker", "http://localhost.:8097"), {})
        self.assertEqual(proxies_for("http://broker", "http://[::ffff:127.0.0.1]:8097"), {})
        self.assertEqual(proxies_for("http://broker", "http://127.0.0.1@shared.invalid"),
                         {"http": "http://broker", "https": "http://broker"})


class TransportTest(unittest.TestCase):
    def test_urllib_uses_selected_listener_and_direct_loopback(self):
        with patch.object(urllib.request, "ProxyHandler", urllib.request.ProxyHandler), \
                patch.object(urllib.request, "_opener", None):
            with endpoint("origin") as origin, endpoint("first") as first, endpoint("second", origin) as second:
                route = first
                route_urllib(lambda: route)
                same_url = "http://shared.invalid/path"
                opener = urllib.request.build_opener()
                with opener.open(same_url, timeout=2) as response:
                    self.assertEqual(response.read(), f"first {same_url}".encode())
                route = second
                with opener.open(same_url, timeout=2) as response:
                    self.assertEqual(response.read(), f"second {same_url}".encode())
                with opener.open("http://shared.invalid/redirect", timeout=2) as response:
                    self.assertEqual(response.read(), b"origin /")
                with self.assertRaisesRegex(urllib.error.URLError, "Tunnel connection failed: 502 second"):
                    opener.open("https://shared.invalid/path", timeout=2)

    @unittest.skipIf(requests is None, "Requests is unavailable")
    def test_requests_overrides_explicit_and_environment_proxies(self):
        with patch.object(requests.Session, "send", requests.Session.send), \
                patch.dict(os.environ, {"no_proxy": "*"}):
            with endpoint("origin") as origin, endpoint("first") as first, endpoint("second", origin) as second:
                route_requests(requests, lambda: second)
                url = "http://shared.invalid/path"
                with requests.Session() as session:
                    session.proxies.update({"http": first, "https": first})
                    result = session.get(url, proxies={"http": first}, timeout=2)
                    self.assertEqual(result.text, f"second {url}")
                    result = session.get("http://shared.invalid/redirect", timeout=2)
                    self.assertEqual(result.text, "origin /")
                    with self.assertRaisesRegex(requests.exceptions.ProxyError, "502 second"):
                        session.get("https://shared.invalid/path", timeout=2)



if __name__ == "__main__":
    unittest.main()
