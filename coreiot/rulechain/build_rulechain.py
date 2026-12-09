#!/usr/bin/env python3
"""Build the importable CoreIOT (ThingsBoard) rule chain "Cold Unit" for T12/T13.

The script bodies live in rule_scripts.txt (one section per script, TBEL and JS), so they
are written and tested once (see test_rulechain.js). This file only wires them into nodes.

    python build_rulechain.py                       -> cold_unit_rule_chain.json (placeholders)
    python build_rulechain.py --bot-token 123:ABC --chat-id 987654321 -o my_chain.json

Import on CoreIOT: Rule chains -> + -> Import rule chain -> pick the JSON -> Apply.
Then set it as the default rule chain of the device profile "cold-unit".
A file built with a real bot token is a secret: keep it out of git (*.local.json is ignored).
Member A, Tech Spec v2 section 7.6.
"""

import argparse
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPT_FILE = HERE / "rule_scripts.txt"
MARK = "// ===== "


def load_scripts():
    """Splits rule_scripts.txt into {"temp_switch.tbel": body, ...}."""
    bodies, name, lines = {}, None, []
    for line in SCRIPT_FILE.read_text(encoding="utf-8").splitlines():
        if line.startswith(MARK) and line.rstrip().endswith("====="):
            if name:
                bodies[name] = "\n".join(lines).strip("\n") + "\n"
            name, lines = line[len(MARK):].split(" ")[0], []
        elif name:
            lines.append(line)
    if name:
        bodies[name] = "\n".join(lines).strip("\n") + "\n"
    return bodies


BODIES = load_scripts()


def body(name):
    if name not in BODIES:
        raise SystemExit(f"{name} is missing in {SCRIPT_FILE.name}")
    return BODIES[name]


def script(name):
    return {
        "scriptLang": "TBEL",
        "tbelScript": body(f"{name}.tbel"),
        "jsScript": body(f"{name}.js"),
    }


def alarm_details(name):
    return {
        "scriptLang": "TBEL",
        "alarmDetailsBuildTbel": body(f"{name}.tbel"),
        "alarmDetailsBuildJs": body(f"{name}.js"),
    }


PKG = "org.thingsboard.rule.engine"


class Chain:
    def __init__(self):
        self.nodes = []
        self.index = {}
        self.connections = []

    def node(self, key, node_type, name, configuration, x, y):
        self.index[key] = len(self.nodes)
        self.nodes.append({
            "additionalInfo": {"description": "", "layoutX": x, "layoutY": y},
            "type": f"{PKG}.{node_type}",
            "name": name,
            "debugMode": False,
            "singletonMode": False,
            "configurationVersion": 0,
            "configuration": configuration,
        })

    def link(self, src, relation, dst):
        self.connections.append({"fromIndex": self.index[src], "toIndex": self.index[dst], "type": relation})


def create_alarm(alarm_type, severity, details):
    cfg = alarm_details(details)
    cfg.update({
        "useMessageAlarmData": False,
        "overwriteAlarmDetails": False,
        "alarmType": alarm_type,
        "severity": severity,
        "propagate": False,
        "relationTypes": [],
        "propagateToOwner": False,
        "propagateToTenant": False,
        "dynamicSeverity": False,
    })
    return cfg


def clear_alarm(alarm_type):
    cfg = alarm_details("details_empty")
    cfg["alarmType"] = alarm_type
    return cfg


def build(bot_token, chat_id):
    c = Chain()
    col = [300, 600, 900, 1200, 1500]

    c.node("switch", "filter.TbMsgTypeSwitchNode", "Message type", {"version": 0}, 50, 400)
    c.node("save_ts", "telemetry.TbMsgTimeseriesNode", "Save telemetry",
           {"defaultTTL": 0, "skipLatestPersistence": False, "useServerTs": False}, col[0], 150)
    c.node("save_client", "telemetry.TbMsgAttributesNode", "Save client attributes",
           {"scope": "CLIENT_SCOPE", "notifyDevice": False, "sendAttributesUpdatedNotification": False,
            "updateAttributesOnlyOnValueChange": True}, col[0], 750)
    c.node("thresholds", "metadata.TbGetAttributesNode", "Get thresholds",
           {"tellFailureIfAbsent": False, "fetchTo": "METADATA", "clientAttributeNames": [],
            "sharedAttributeNames": ["temp_max", "temp_delay_s", "door_max_s"],
            "serverAttributeNames": ["breach_since", "door_since"], "latestTsKeyNames": [],
            "getLatestValueWithTs": False}, col[0], 350)

    # Temperature branch
    c.node("temp_switch", "filter.TbJsSwitchNode", "Evaluate temperature", script("temp_switch"), col[1], 200)
    c.node("set_breach", "transform.TbTransformMsgNode", "Set breach_since", script("set_breach_since"), col[2], 50)
    c.node("reset_breach", "transform.TbTransformMsgNode", "Reset breach_since", script("reset_breach_since"), col[2], 150)
    c.node("alarm_temp", "action.TbCreateAlarmNode", "Create HighTemperature",
           create_alarm("HighTemperature", "CRITICAL", "details_temp"), col[2], 250)
    c.node("clear_temp", "action.TbClearAlarmNode", "Clear HighTemperature", clear_alarm("HighTemperature"), col[2], 350)

    # Door branch
    c.node("door_switch", "filter.TbJsSwitchNode", "Evaluate door", script("door_switch"), col[1], 500)
    c.node("set_door", "transform.TbTransformMsgNode", "Set door_since", script("set_door_since"), col[2], 450)
    c.node("reset_door", "transform.TbTransformMsgNode", "Reset door_since", script("reset_door_since"), col[2], 550)
    c.node("alarm_door", "action.TbCreateAlarmNode", "Create DoorOpen",
           create_alarm("DoorOpen", "MAJOR", "details_door"), col[2], 650)
    c.node("clear_door", "action.TbClearAlarmNode", "Clear DoorOpen", clear_alarm("DoorOpen"), col[2], 750)

    c.node("save_server", "telemetry.TbMsgAttributesNode", "Save breach timers",
           {"scope": "SERVER_SCOPE", "notifyDevice": False, "sendAttributesUpdatedNotification": False,
            "updateAttributesOnlyOnValueChange": False}, col[3], 100)

    # AI branch (T09 results from the gateway)
    c.node("ai_switch", "filter.TbJsSwitchNode", "Evaluate AI result", script("ai_switch"), col[1], 850)
    c.node("alarm_ai", "action.TbCreateAlarmNode", "Create AnomalyDetected",
           create_alarm("AnomalyDetected", "WARNING", "details_ai"), col[2], 850)
    c.node("clear_ai", "action.TbClearAlarmNode", "Clear AnomalyDetected", clear_alarm("AnomalyDetected"), col[2], 950)

    # Threshold sync (FR14)
    c.node("sync_filter", "filter.TbJsFilterNode", "temp_max_req in range?", script("sync_filter"), col[1], 1050)
    c.node("sync_transform", "transform.TbTransformMsgNode", "temp_max_req -> temp_max", script("sync_transform"), col[2], 1050)
    c.node("save_shared", "telemetry.TbMsgAttributesNode", "Save shared temp_max",
           # Saved (and pushed) every time, even when unchanged: the push is the node's
           # confirmation that clears its pending local change. The node never answers a
           # set_config with a report, so this cannot loop.
           {"scope": "SHARED_SCOPE", "notifyDevice": True, "sendAttributesUpdatedNotification": False,
            "updateAttributesOnlyOnValueChange": False}, col[3], 1050)

    # Node offline (TC9): from the gateway's node_online telemetry (on time), and from
    # CoreIOT's inactivity event (needs server attribute inactivityTimeout = 90000)
    c.node("alarm_offline", "action.TbCreateAlarmNode", "Create NodeOffline",
           create_alarm("NodeOffline", "CRITICAL", "details_empty"), col[1], 1200)
    c.node("clear_offline", "action.TbClearAlarmNode", "Clear NodeOffline", clear_alarm("NodeOffline"), col[1], 1300)
    c.node("liveness", "filter.TbJsSwitchNode", "Evaluate node_online", script("liveness_switch"), col[0], 1250)

    # Dashboard RPC (silence_alarm) must reach the gateway. Root does this, but this chain
    # replaces Root for the cold-unit profile, so it needs its own RPC node.
    c.node("rpc", "rpc.TbSendRPCRequestNode", "RPC call request", {"timeoutInSeconds": 60}, col[1], 1400)

    # Notifications (T13)
    c.node("tg_raised", "transform.TbTransformMsgNode", "Telegram text (raised)", script("telegram_raised"), col[3], 450)
    c.node("tg_cleared", "transform.TbTransformMsgNode", "Telegram text (cleared)", script("telegram_cleared"), col[3], 650)
    c.node("telegram", "rest.TbRestApiCallNode", "Send Telegram", {
        "restEndpointUrlPattern": f"https://api.telegram.org/bot{bot_token}/sendMessage",
        "requestMethod": "POST",
        "useSimpleClientHttpFactory": False,
        "parseToPlainText": False,
        "ignoreRequestBody": False,
        "enableProxy": False,
        "useSystemProxyProperties": False,
        "proxyScheme": None, "proxyHost": None, "proxyPort": 0, "proxyUser": None, "proxyPassword": None,
        "readTimeoutMs": 10000,
        "maxParallelRequestsCount": 0,
        "headers": {"Content-Type": "application/json"},
        "useRedisQueueForMsgPersistence": False, "trimQueue": None, "maxQueueSize": None,
        "credentials": {"type": "anonymous"},
    }, col[4], 550)

    # Wiring
    c.link("switch", "Post telemetry", "save_ts")
    c.link("switch", "Post telemetry", "thresholds")
    c.link("switch", "Post telemetry", "ai_switch")
    c.link("switch", "Post telemetry", "liveness")
    c.link("liveness", "Offline", "alarm_offline")
    c.link("liveness", "Online", "clear_offline")
    c.link("switch", "Post attributes", "save_client")
    c.link("switch", "Post attributes", "sync_filter")
    c.link("switch", "Inactivity Event", "alarm_offline")
    c.link("switch", "Activity Event", "clear_offline")
    c.link("switch", "RPC Request to Device", "rpc")

    c.link("thresholds", "Success", "temp_switch")
    c.link("thresholds", "Success", "door_switch")

    c.link("temp_switch", "Breach started", "set_breach")
    c.link("temp_switch", "Alarm", "alarm_temp")
    c.link("temp_switch", "Back to normal", "reset_breach")
    c.link("temp_switch", "Back to normal", "clear_temp")
    c.link("temp_switch", "Normal", "clear_temp")
    c.link("set_breach", "Success", "save_server")
    c.link("reset_breach", "Success", "save_server")

    c.link("door_switch", "Door opened", "set_door")
    c.link("door_switch", "Alarm", "alarm_door")
    c.link("door_switch", "Door closed", "reset_door")
    c.link("door_switch", "Door closed", "clear_door")
    c.link("door_switch", "Closed", "clear_door")
    c.link("set_door", "Success", "save_server")
    c.link("reset_door", "Success", "save_server")

    c.link("ai_switch", "Anomaly", "alarm_ai")
    c.link("ai_switch", "No anomaly", "clear_ai")

    c.link("sync_filter", "True", "sync_transform")
    c.link("sync_transform", "Success", "save_shared")

    for created in ("alarm_temp", "alarm_door", "alarm_ai", "alarm_offline"):
        c.link(created, "Created", "tg_raised")
    for cleared in ("clear_temp", "clear_door", "clear_ai", "clear_offline"):
        c.link(cleared, "Cleared", "tg_cleared")
    c.link("tg_raised", "Success", "telegram")
    c.link("tg_cleared", "Success", "telegram")

    for node in c.nodes:
        cfg = node["configuration"]
        for key in ("tbelScript", "jsScript"):
            if key in cfg:
                cfg[key] = cfg[key].replace("TELEGRAM_CHAT_ID", chat_id)

    return {
        "ruleChain": {
            "name": "Cold Unit",
            "type": "CORE",
            "firstRuleNodeId": None,
            "root": False,
            "debugMode": False,
            "configuration": None,
            "additionalInfo": {"description": "Cold storage: thresholds, door, AI, offline, Telegram (T12, T13)"},
        },
        "metadata": {
            "firstNodeIndex": c.index["switch"],
            "nodes": c.nodes,
            "connections": c.connections,
            "ruleChainConnections": None,
        },
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bot-token", default="TELEGRAM_BOT_TOKEN")
    ap.add_argument("--chat-id", default="TELEGRAM_CHAT_ID")
    ap.add_argument("-o", "--output", default=str(HERE / "cold_unit_rule_chain.json"))
    args = ap.parse_args()
    chain = build(args.bot_token, args.chat_id)
    Path(args.output).write_text(json.dumps(chain, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"wrote {args.output}: {len(chain['metadata']['nodes'])} nodes, "
          f"{len(chain['metadata']['connections'])} connections")


if __name__ == "__main__":
    main()
