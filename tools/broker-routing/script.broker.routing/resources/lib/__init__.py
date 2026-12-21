"""Network policy for one Kodi Python plug-in interpreter."""

import json
import urllib.request
from urllib.parse import quote, urlsplit

from .policy import (
    ADDON_ID, CUTVAM, DIRECT, ISA_PROPERTY, PLAYBACK_PROPERTY,
    Policy, callback_from_url, is_loopback, menu_entries, provider_name,
)


def route_for_invocation():
    return None


def proxies_for(route, url):
    if route == DIRECT or is_loopback(url):
        return {}
    return {"http": route, "https": route}


def route_requests(requests, current_route):
    send = requests.Session.send

    def managed_send(session, request, **kwargs):
        # Prepared requests and redirect sends pass here as well as Session.request.
        kwargs["proxies"] = proxies_for(current_route(), request.url)
        return send(session, request, **kwargs)

    requests.Session.send = managed_send


def route_urllib(current_route):
    original = urllib.request.ProxyHandler

    class ManagedProxyHandler(original):
        def __init__(self, proxies=None):
            super().__init__({"http": DIRECT, "https": DIRECT})

        def proxy_open(self, request, proxy, scheme):
            route = current_route()
            if route != DIRECT and not is_loopback(request.full_url):
                request.set_proxy(urlsplit(route).netloc, "http")
            return None

    urllib.request.ProxyHandler = ManagedProxyHandler
    urllib.request._opener = None



def suppress_cutvam_global_proxy(xbmc):
    execute = xbmc.executeJSONRPC

    def no_global_proxy(request):
        try:
            query = json.loads(request)
        except (TypeError, ValueError):
            return execute(request)
        if (
            isinstance(query, dict)
            and query.get("method") == "Settings.GetSettingValue"
            and isinstance(query.get("params"), dict)
            and query["params"].get("setting") == "network.usehttpproxy"
        ):
            return json.dumps({"jsonrpc": "2.0", "id": query.get("id"), "result": {"value": False}})
        return execute(request)

    xbmc.executeJSONRPC = no_global_proxy


def tag_item(item, route):
    item.setProperty(PLAYBACK_PROPERTY, route)
    item.setProperty(ISA_PROPERTY, route)


def route_vfs(xbmcvfs, current_route):
    def path_for(path):
        if not isinstance(path, str):
            return path
        url, _, options = path.partition("|")
        if urlsplit(url).scheme not in ("http", "https"):
            return path
        options = [
            option for option in options.split("&")
            if option and option.partition("=")[0].lower() != "broker-routing"
        ]
        options.append("broker-routing=" + quote(current_route(), safe=""))
        return url + "|" + "&".join(options)

    class File(xbmcvfs.File):
        def __init__(self, filepath, mode="r"):
            super().__init__(path_for(filepath), mode)

    class Stat(xbmcvfs.Stat):
        def __init__(self, path):
            super().__init__(path_for(path))

    copy = xbmcvfs.copy
    exists = xbmcvfs.exists

    xbmcvfs.File = File
    xbmcvfs.Stat = Stat
    xbmcvfs.exists = lambda path: exists(path_for(path))
    xbmcvfs.copy = lambda source, destination: copy(path_for(source), path_for(destination))


def route_playback(xbmc, xbmcgui, xbmcplugin, current_route):
    resolve = xbmcplugin.setResolvedUrl
    add_item = xbmcplugin.addDirectoryItem
    add_items = xbmcplugin.addDirectoryItems

    def resolved(handle, succeeded, listitem):
        if succeeded:
            tag_item(listitem, current_route())
        return resolve(handle, succeeded, listitem)

    def directory_item(handle, url, listitem, isFolder=False, totalItems=0):
        if not isFolder and urlsplit(url).scheme in ("http", "https"):
            tag_item(listitem, current_route())
        return add_item(handle, url, listitem, isFolder, totalItems)

    def directory_items(handle, items, totalItems=0):
        for url, listitem, is_folder in items:
            if not is_folder and urlsplit(url).scheme in ("http", "https"):
                tag_item(listitem, current_route())
        return add_items(handle, items, totalItems)

    class Player(xbmc.Player):
        def play(self, item="", listitem=None, windowed=False, startpos=-1):
            if listitem is None and isinstance(item, str) and urlsplit(item).scheme in ("http", "https"):
                listitem = xbmcgui.ListItem(path=item, offscreen=True)
            if listitem is not None:
                tag_item(listitem, current_route())
                return super().play(item, listitem, windowed, startpos)
            return super().play(item, windowed=windowed, startpos=startpos)

    xbmcplugin.setResolvedUrl = resolved
    xbmcplugin.addDirectoryItem = directory_item
    xbmcplugin.addDirectoryItems = directory_items
    xbmc.Player = Player


def install(addon_id, argv):
    global route_for_invocation

    import xbmc
    import xbmcaddon
    import xbmcgui
    import xbmcplugin
    import xbmcvfs

    policy = Policy(xbmcaddon.Addon(ADDON_ID))
    callback = callback_from_url(argv[0])
    route = policy.select(addon_id, callback)

    def current_route():
        return route

    route_for_invocation = current_route

    # CodeQuick owns deserialization. At dispatch we can use its decoded item ID.
    if addon_id == CUTVAM:
        suppress_cutvam_global_proxy(xbmc)
        from codequick.support import dispatcher

        parse_args = dispatcher.parse_args
        inventory = None
        has_provider_rules = any(key.startswith(CUTVAM + "/") for key in policy.routes)

        def select_provider(*args, **kwargs):
            nonlocal route, inventory
            parse_args(*args, **kwargs)
            item = dispatcher.params.get("item_id")
            if isinstance(item, list) and len(item) == 1:
                item = item[0]
            if not isinstance(item, str):
                item = ""
            callback = callback_from_url(dispatcher.selector)
            if item and not provider_name(callback) and has_provider_rules and inventory is None:
                cutvam = xbmcaddon.Addon(addon_id)
                inventory = menu_entries(xbmcvfs.translatePath(cutvam.getAddonInfo("path")))
            route = policy.select(addon_id, callback, item, inventory=inventory)

        dispatcher.parse_args = select_provider

    try:
        import requests
    except ModuleNotFoundError as error:
        if error.name != "requests":
            raise
    else:
        route_requests(requests, current_route)
    route_urllib(current_route)
    route_playback(xbmc, xbmcgui, xbmcplugin, current_route)
    route_vfs(xbmcvfs, current_route)
