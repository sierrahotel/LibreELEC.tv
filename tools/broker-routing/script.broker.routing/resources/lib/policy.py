"""Managed routing configuration and CUTVAM menu metadata."""

import ast
import ipaddress
import json
import re
from pathlib import Path
from urllib.parse import unquote, urlsplit

ADDON_ID = "script.broker.routing"
CUTVAM = "plugin.video.catchuptvandmore"
PLAYBACK_PROPERTY = "broker.routing.proxy"
ISA_PROPERTY = "inputstream.adaptive.broker_route"
DIRECT = "direct"
ROUTE_LABELS = {
    "": "Inherit",
    DIRECT: "Direct",
    "local": "Broker listener 1",
    "regional": "Broker listener 2",
}
_HOST = re.compile(r"[a-z0-9.-]+", re.IGNORECASE | re.ASCII)
_PROVIDER = re.compile(r"resources\.lib\.(?:channels|websites)\.[a-z0-9_.]+", re.IGNORECASE | re.ASCII)


def parse_routes(settings):
    routes = json.loads(settings.getSetting("routes"))
    if not isinstance(routes, dict) or any(
        not isinstance(route, str) or route not in ROUTE_LABELS for route in routes.values()
    ):
        raise ValueError("Invalid routing table")
    return routes


def proxy_endpoint(settings, listener):
    host = settings.getSetting(f"{listener}_host").strip()
    port = int(settings.getSetting(f"{listener}_port"))
    try:
        ip = ipaddress.ip_address(host.strip("[]"))
    except ValueError:
        if not _HOST.fullmatch(host):
            raise ValueError(f"Enter a host for {ROUTE_LABELS[listener]}") from None
    else:
        host = f"[{ip}]" if ip.version == 6 else str(ip)
    if not 1 <= port <= 65535:
        raise ValueError(f"Invalid port for {ROUTE_LABELS[listener]}")
    return f"http://{host}:{port}"


def provider_name(callback):
    module, _, _ = callback.strip("/").partition(":")
    module = module.replace("/", ".")
    if _PROVIDER.fullmatch(module):
        return module
    return ""


def menu_entries(addon_path):
    """Read literal menu declarations without importing CUTVAM providers."""
    inventory = {}
    for filename in sorted((Path(addon_path) / "resources/lib/skeletons").glob("*.py")):
        source = ast.parse(filename.read_bytes(), filename=str(filename))
        for statement in source.body:
            if not isinstance(statement, ast.Assign) or not isinstance(statement.value, ast.Dict):
                continue
            if not any(isinstance(target, ast.Name) and target.id == "menu" for target in statement.targets):
                continue
            for key, entry in zip(statement.value.keys, statement.value.values):
                if not isinstance(key, ast.Constant) or not isinstance(key.value, str):
                    continue
                if not isinstance(entry, ast.Dict):
                    continue
                fields = {
                    k.value: v.value
                    for k, v in zip(entry.keys, entry.values)
                    if isinstance(k, ast.Constant) and isinstance(v, ast.Constant)
                }
                callback = str(fields.get("route") or fields.get("resolver") or "")
                provider = provider_name(callback)
                if provider:
                    entries = inventory.setdefault(provider, {})
                    entries[key.value] = str(fields.get("label") or key.value)
    return inventory


def callback_from_url(url):
    path = unquote(urlsplit(url).path).strip("/")
    if ":" not in path and "/" in path:
        module, handler = path.rsplit("/", 1)
        return f"{module}:{handler}"
    return path


class Policy:
    def __init__(self, settings):
        self.routes = parse_routes(settings)
        self.proxies = {
            listener: proxy_endpoint(settings, listener)
            for listener in ("local", "regional")
            if settings.getSettingBool(f"{listener}_enabled")
        }
        self.default = self.proxies.get("local", DIRECT)

    def select(self, addon_id, callback="", item_id="", *, inventory=None):
        provider = provider_name(callback) if addon_id == CUTVAM else ""
        if addon_id == CUTVAM and not provider and item_id and inventory:
            matches = [module for module, entries in inventory.items() if item_id in entries]
            if len(matches) == 1:
                provider = matches[0]
        keys = [addon_id]
        if provider:
            keys.append(f"{addon_id}/{provider}")
            if item_id:
                keys.append(f"{keys[-1]}/{item_id}")
        for key in reversed(keys):
            route = self.routes.get(key)
            if route == DIRECT:
                return DIRECT
            if route in self.proxies:
                return self.proxies[route]
        return self.default


def is_loopback(url):
    host = urlsplit(url).hostname
    if host is None:
        return False
    if host.rstrip(".").lower() == "localhost":
        return True
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        return False
    mapped = getattr(address, "ipv4_mapped", None)
    return (mapped or address).is_loopback
