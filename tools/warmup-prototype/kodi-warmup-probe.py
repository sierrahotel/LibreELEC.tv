#!/usr/bin/env python3
"""Run on LibreELEC with python3; the launcher executes the probe INSIDE Kodi.

No compiler, pip packages or provider account is required. Default manifest is
the public dash.js test vector. This tests transport, not ISA/DRM playback.
"""
import argparse
import gc
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid
from urllib.parse import urlencode, urlsplit
from urllib.request import ProxyHandler, Request, build_opener
import xml.etree.ElementTree as ET

class ProbeError(Exception):
    pass


MANIFEST = "https://dash.akamaized.net/envivio/EnvivioDash3/manifest.mpd"


def write_report(path, report):
    path = Path(path)
    fd, temporary = tempfile.mkstemp(prefix=".warmup-report-", dir=str(path.parent))
    try:
        with os.fdopen(fd, "w") as output:
            json.dump(report, output, indent=2)
            output.write("\n")
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def snapshot(endpoint):
    # Control/status requests must not use Kodi's VFS or its prepared CDN pool.
    opener = build_opener(ProxyHandler({}))
    with opener.open(Request(endpoint.rstrip("/") + "/status",
                             headers={"Connection": "close"}), timeout=4) as response:
        data = json.loads(response.read(4 * 1024 * 1024))
    proxy = data.get("forward_proxy", {})
    return {"build": data.get("build"), "version": data.get("version"),
            "warmup": proxy.get("warmup"), "running": proxy.get("running"),
            "listen_port": proxy.get("listen_port"),
            "regional_enabled": proxy.get("regional_enabled"),
            "regional_listen_port": proxy.get("regional_listen_port"),
            "counters": proxy.get("counters", {}),
            "warmup_bandwidth": data.get("bandwidth", {}).get("warmup")}


def events(state):
    return ((state or {}).get("warmup") or {}).get("events", [])


def summarize(before, prepared, after):
    old = {event.get("connection") for event in events(before)}
    ids = {event.get("connection") for event in events(prepared)
           if event.get("event") == "attached" and event.get("connection") not in old}
    ids.discard(None)
    relevant = [event for event in events(after) if event.get("connection") in ids]
    verified = [identity for identity in ids
                if {"attached", "promoted", "completed"} <=
                {event.get("event") for event in relevant if event.get("connection") == identity}]
    return {"new_prepared_connections": len(ids), "verified_connections": len(verified),
            "events": relevant,
            "note": "Run with other clients idle; status events have no probe-specific request ID."}


def validate(config):
    original = config["manifest"]
    manifest = original.strip()
    parsed = urlsplit(manifest)
    if (parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password or
            "|" in manifest or any(c.isspace() for c in manifest)):
        raise ProbeError("manifest must be a single HTTPS URL without Kodi options or credentials")
    proxy = urlsplit(config["proxy"])
    if (proxy.scheme != "http" or not proxy.hostname or not proxy.port or
            proxy.username or proxy.password or proxy.query or proxy.fragment or proxy.path not in ("", "/")):
        raise ProbeError("proxy must be http://HOST:PORT")
    if config["route"] not in ("direct", "regional") or not 0 <= config["delay"] <= 120:
        raise ProbeError("invalid route or delay")
    config["manifest"] = manifest
    config["proxy"] = config["proxy"].rstrip("/")
    return original != manifest


def run_kodi(config_file):
    import xbmc
    import xbmcaddon
    import xbmcvfs

    config = json.loads(Path(config_file).read_text())
    report = {"probe_version": 3, "run_id": config["run_id"], "finished": False, "result": "RUNNING",
              "route": config["route"], "proxy": config["proxy"], "delay_seconds": config["delay"],
              "kodi_version": xbmc.getInfoLabel("System.BuildVersion"),
              "scope": "Native Kodi VFS preparation/handoff only; no ISA decoder or DRM session."}

    def stage(name, **fields):
        report.update(stage=name, timestamp_utc=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), **fields)
        write_report(config["output"], report)
        xbmc.log("[warmup-probe] " + name, xbmc.LOGINFO)

    def status(name):
        try:
            state = snapshot(endpoint)
            report[name] = state
            return state
        except Exception as error:
            report[name + "_error"] = {"type": type(error).__name__, "http_status": getattr(error, "code", None)}
            return None

    try:
        stage("preflight")
        report["trimmed_manifest_whitespace"] = validate(config)
        report["manifest_host"] = urlsplit(config["manifest"]).hostname
        stage("read_isa_settings")
        isa = xbmcaddon.Addon("inputstream.adaptive")
        endpoint = isa.getSettingString("adaptivestream.broker.endpoint").strip().rstrip("/")
        token_present = bool(isa.getSettingString("adaptivestream.broker.token").strip())
        if not endpoint or not token_present:
            raise ProbeError("Set ISA broker endpoint and token before testing; the native hook reads these settings")
        address = urlsplit(endpoint)
        if (address.scheme not in ("http", "https") or not address.hostname or address.username or
                address.password or address.query or address.fragment or address.path not in ("", "/")):
            raise ProbeError("ISA broker endpoint must be an HTTP(S) broker origin, normally port 8099")
        report["isa"] = {"version": isa.getAddonInfo("version"), "endpoint": endpoint,
                         "token_present": token_present}
        stage("read_advancedsettings")
        path = xbmcvfs.translatePath("special://masterprofile/advancedsettings.xml")
        if not Path(path).is_file():
            raise ProbeError("advancedsettings.xml is missing from Kodi master profile; enable brokerwarmup and restart Kodi")
        advanced = ET.parse(path).getroot()
        enabled = (advanced.findtext("network/brokerwarmup") or "").strip().lower() == "true"
        report["advancedsettings"] = {"brokerwarmup": enabled,
                                      "curlidletimeout": advanced.findtext("network/curlidletimeout", "30")}
        if not enabled:
            raise ProbeError("Set <network><brokerwarmup>true</brokerwarmup></network> in advancedsettings.xml and restart Kodi")
        stage("broker_preflight")
        before = status("before")
        if before is not None:
            warm = before.get("warmup")
            if not isinstance(warm, dict) or warm.get("enabled") is False or "events" not in warm:
                raise ProbeError("Broker warmup is disabled or this broker lacks the prototype; enable BROKER_WARMUP_ENABLED=1 and restart it")
            if config["route"] == "regional" and not before.get("regional_enabled"):
                raise ProbeError("Broker regional listener is not enabled")
        options = {"broker-routing": config["proxy"], "seekable": "0"}
        warm_url = config["manifest"] + "|" + urlencode(dict(options, **{"broker-warmup": config["route"]}))
        normal_url = config["manifest"] + "|" + urlencode(options)
        stage("preparing")
        started = time.monotonic()
        prepared_file = xbmcvfs.File(warm_url)
        prepared_file.close()
        del prepared_file
        gc.collect()  # Return the easy/multi pair to Kodi's shared pool.
        report["preparation_seconds"] = round(time.monotonic() - started, 3)
        prepared = status("after_prepare")
        stage("waiting", warning="A VFS constructor returning is not proof of preparation; check broker events")
        if xbmc.Monitor().waitForAbort(config["delay"]):
            raise ProbeError("Kodi is shutting down")
        stage("foreground_read")
        started = time.monotonic()
        # Kodi 21.3's Python File.readBytes() clamps reads to GetLength().
        # CCurlFile reports 0 for compressed/chunked responses even with data
        # buffered. Native CFile::Copy instead reads until EOF, including when
        # length is unknown. It uses the same CCurlFile/pool/route for the GET.
        report["foreground_method"] = "native_vfs_copy"
        with tempfile.TemporaryDirectory(prefix="warmup-body-", dir=str(Path(config["output"]).parent)) as tmp:
            destination = Path(tmp) / "manifest.mpd"
            copied = xbmcvfs.copy(normal_url, str(destination))
            report["native_copy_success"] = bool(copied)
            if not copied:
                raise ProbeError("Kodi native VFS copy failed; check after_failure/evidence and Kodi's CurlFile errors")
            if destination.stat().st_size > 1024 * 1024:
                raise ProbeError("Downloaded manifest exceeds probe's 1 MiB parsing limit")
            body = destination.read_bytes()
        report["foreground_seconds"] = round(time.monotonic() - started, 3)
        report["manifest_bytes"] = len(body)
        # Capture transport evidence BEFORE parsing, including empty responses.
        after = status("after_foreground")
        evidence = summarize(before, prepared, after)
        report["evidence"] = evidence
        if not body:
            raise ProbeError("Kodi VFS returned zero bytes; check after_foreground/evidence and Kodi's CurlFile errors")
        if ET.fromstring(body).tag.rsplit("}", 1)[-1] != "MPD":
            raise ProbeError("Foreground response is not a DASH MPD")
        if evidence["verified_connections"] == 1 and evidence["new_prepared_connections"] == 1:
            report["result"] = "PASS: broker observed attachment, promotion and completion on the same connection"
        else:
            report["result"] = "UNVERIFIED: manifest read succeeded, but matching warmup handoff was not proved"
            report["next_checks"] = [
                "Restart Kodi before one fresh test; keep other clients idle.",
                "Check that the running Kodi binary contains kodi-900.12-broker-warmup.patch.",
                "The broker may have reclaimed/expired the prepared connection, or Kodi used cold fallback.",
                "Inspect this report and Kodi's log at the probe timestamps; no C++ compiler is needed."]
    except Exception as error:
        report["result"] = "FAIL"
        # Only our own validation messages are logged; foreign exceptions may
        # include signed URLs or credentials. Do not copy them into the report.
        report["error_type"] = type(error).__name__
        if isinstance(error, ProbeError):
            report["error"] = str(error)
        else:
            report["error"] = "Probe stopped at the reported stage; inspect Kodi log for details"
    finally:
        if "after_prepare" in report and "after_foreground" not in report:
            final_state = status("after_failure")
            report["evidence"] = summarize(report.get("before"), report.get("after_prepare"), final_state)
        report["finished"] = True
        stage("finished", stopped_at=report.get("stage"))
        xbmc.log("[warmup-probe] " + report["result"] + "; report: " + config["output"], xbmc.LOGINFO)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="jacinda.lan", help="broker hostname")
    parser.add_argument("--route", choices=("direct", "regional"), default="regional")
    parser.add_argument("--proxy", help="override http://HOST:8100 or :8101")
    parser.add_argument("--manifest", default=MANIFEST)
    parser.add_argument("--delay", type=float, default=10)
    parser.add_argument("--output", default="/storage/warmup-probe-report.json")
    args = parser.parse_args()
    config = vars(args)
    config["proxy"] = args.proxy or "http://{}:{}".format(args.host, 8100 if args.route == "direct" else 8101)
    config["output"] = str(Path(args.output).resolve())
    config["run_id"] = uuid.uuid4().hex
    validate(config)
    script = str(Path(__file__).resolve())
    if any(c in script or c in config["output"] for c in (",", "(", ")", "\n", "\r")):
        parser.error("use script/output paths without commas, parentheses or newlines")
    import shutil
    sender = shutil.which("kodi-send")
    if not sender:
        parser.error("kodi-send is missing; run this on the LibreELEC RPi with Kodi running")
    directory = tempfile.mkdtemp(prefix="warmup-probe-", dir=str(Path(config["output"]).parent))
    config_file = str(Path(directory) / "config.json")
    write_report(config_file, config)
    print("Starting probe inside Kodi; report: " + config["output"], flush=True)
    result = subprocess.run([sender, "--action=RunScript(" + script + "," + config_file + ")"],
                            capture_output=True, text=True, timeout=10)
    if result.returncode:
        raise SystemExit("kodi-send failed; check Kodi is running and its event server is enabled")
    deadline = time.monotonic() + args.delay + 150
    startup_deadline = time.monotonic() + 15
    last_stage = None
    while time.monotonic() < deadline:
        try:
            report = json.loads(Path(config["output"]).read_text())
            if report.get("run_id") == config["run_id"]:
                if report.get("stage") != last_stage:
                    last_stage = report.get("stage")
                    print("Kodi: " + str(last_stage), flush=True)
                if report.get("finished"):
                    print(report["result"])
                    if report.get("error"):
                        print(report["error"])
                    if report.get("foreground_seconds") is not None:
                        print("Foreground: {} s; {} bytes".format(report["foreground_seconds"], report["manifest_bytes"]))
                    os.unlink(config_file)
                    os.rmdir(directory)
                    return 0 if report["result"].startswith("PASS:") else 1
        except (OSError, ValueError):
            pass
        if last_stage is None and time.monotonic() >= startup_deadline:
            break
        time.sleep(.5)
    print("No completed Kodi report. Check /storage/.kodi/temp/kodi.log for [warmup-probe] and Python errors.")
    print("Private launcher configuration retained at: " + config_file)
    return 2


if __name__ == "__main__":
    if len(sys.argv) == 2 and sys.argv[1].endswith("/config.json"):
        run_kodi(sys.argv[1])
    else:
        sys.exit(main())
