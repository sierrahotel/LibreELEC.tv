"""Edit the list of installed video add-ons and CUTVAM providers."""

import json

import xbmc
import xbmcaddon
import xbmcgui
import xbmcvfs

from resources.lib.policy import ADDON_ID, CUTVAM, ROUTE_LABELS, menu_entries, parse_routes


def video_addons():
    payload = {
        "jsonrpc": "2.0",
        "method": "Addons.GetAddons",
        "params": {
            "type": "xbmc.python.pluginsource",
            "content": "video",
            "properties": ["name", "path"],
            "limits": {"start": 0, "end": 0},
        },
        "id": 1,
    }
    response = json.loads(xbmc.executeJSONRPC(json.dumps(payload)))
    if "error" in response:
        raise ValueError(response["error"]["message"])
    return sorted(response["result"].get("addons", []), key=lambda addon: addon["name"].casefold())


def edit_route(settings, dialog, routes, key, label):
    choices = list(ROUTE_LABELS)
    current = choices.index(routes.get(key, ""))
    selected = dialog.select(label, list(ROUTE_LABELS.values()), preselect=current)
    if selected < 0:
        return
    if choices[selected]:
        routes[key] = choices[selected]
    else:
        routes.pop(key, None)
    settings.setSettingString("routes", json.dumps(routes, sort_keys=True))


def edit_cutvam(settings, dialog, routes, addon):
    providers = menu_entries(xbmcvfs.translatePath(addon["path"]))
    modules = sorted(providers)
    labels = ["Catch-up TV & More default"] + [
        module.removeprefix("resources.lib.").removeprefix("channels.").replace(".", " / ").upper()
        for module in modules
    ]
    selected = -1
    while (selected := dialog.select(addon["name"], labels, preselect=selected)) >= 0:
        if selected == 0:
            edit_route(settings, dialog, routes, CUTVAM, labels[selected])
            continue
        module = modules[selected - 1]
        provider_key = f"{CUTVAM}/{module}"
        entries = sorted(providers[module].items(), key=lambda entry: (entry[1].casefold(), entry[0]))
        entry_labels = ["Provider default"] + [
            f"{label} ({item})" for item, label in entries
        ]
        choice = -1
        while (choice := dialog.select(labels[selected], entry_labels, preselect=choice)) >= 0:
            key = provider_key if choice == 0 else f"{provider_key}/{entries[choice - 1][0]}"
            edit_route(settings, dialog, routes, key, labels[selected])


def main():
    dialog = xbmcgui.Dialog()
    settings = xbmcaddon.Addon(ADDON_ID)
    try:
        addons = video_addons()
        routes = parse_routes(settings)
        selected = -1
        while True:
            names = ["Listener settings"] + [
                f"{addon['name']}  [{ROUTE_LABELS[routes.get(addon['addonid'], '')]}]"
                for addon in addons
            ]
            selected = dialog.select("Broker routing", names, preselect=selected)
            if selected < 0:
                break
            if selected == 0:
                settings.openSettings()
                continue
            addon = addons[selected - 1]
            if addon["addonid"] == CUTVAM:
                edit_cutvam(settings, dialog, routes, addon)
            else:
                edit_route(settings, dialog, routes, addon["addonid"], addon["name"])
    except (ValueError, OSError, SyntaxError) as error:
        dialog.ok("Broker routing", str(error))


if __name__ == "__main__":
    main()
