// Offline test of the "Cold Unit" rule chain (T12, T13). Run: node test_rulechain.js
// It loads cold_unit_rule_chain.json, walks the real node graph and connections, and runs
// the real scripts. The TBEL variants are run too, with small shims (parseDouble, toFixed):
// the scripts are written in the syntax TBEL and JavaScript share, so this checks their
// logic, not the TBEL engine itself. Rule-node behaviour (attributes, alarms) is modelled
// after ThingsBoard's documented semantics.
"use strict";
const fs = require("fs");
const path = require("path");

const chain = JSON.parse(fs.readFileSync(path.join(__dirname, "cold_unit_rule_chain.json"), "utf8"));
const nodes = chain.metadata.nodes;
const links = chain.metadata.connections;

let failures = 0;
let checks = 0;
function check(cond, label) {
    checks++;
    if (!cond) {
        failures++;
        console.log("  FAIL " + label);
    }
}

const TYPE_RELATION = {
    POST_TELEMETRY_REQUEST: "Post telemetry",
    POST_ATTRIBUTES_REQUEST: "Post attributes",
    INACTIVITY_EVENT: "Inactivity Event",
    ACTIVITY_EVENT: "Activity Event",
};

function compile(body, lang) {
    const shims = lang === "TBEL"
        ? "var parseDouble = function (s) { return parseFloat(s); };" +
          "var toFixed = function (v, n) { return Number(Number(v).toFixed(n)); };"
        : "";
    return new Function("msg", "metadata", "msgType", shims + body);
}

function makeWorld(lang) {
    return {lang, attrs: {}, alarms: {}, telegram: [], pushes: [], failures: []};
}

function attrsOf(world, device) {
    if (!world.attrs[device]) world.attrs[device] = {SHARED_SCOPE: {}, SERVER_SCOPE: {}, CLIENT_SCOPE: {}};
    return world.attrs[device];
}

function run(world, index, msg, metadata, msgType) {
    const node = nodes[index];
    const cfg = node.configuration;
    const type = node.type.split(".").pop();
    const device = metadata.deviceName;
    let relations = [];
    let out = {msg, metadata, msgType};
    const script = (key) => compile(cfg[world.lang === "TBEL" ? key + "Tbel" : key + "Js"] ||
        cfg[world.lang === "TBEL" ? "tbelScript" : "jsScript"], world.lang);

    switch (type) {
        case "TbMsgTypeSwitchNode":
            relations = [TYPE_RELATION[msgType] || "Other"];
            break;
        case "TbMsgTimeseriesNode":
            relations = ["Success"];
            break;
        case "TbGetAttributesNode": {
            const a = attrsOf(world, device);
            const md = Object.assign({}, metadata);
            for (const k of cfg.sharedAttributeNames) if (k in a.SHARED_SCOPE) md["shared_" + k] = String(a.SHARED_SCOPE[k]);
            for (const k of cfg.serverAttributeNames) if (k in a.SERVER_SCOPE) md["ss_" + k] = String(a.SERVER_SCOPE[k]);
            out = {msg, metadata: md, msgType};
            relations = ["Success"];
            break;
        }
        case "TbJsSwitchNode":
            relations = compile(world.lang === "TBEL" ? cfg.tbelScript : cfg.jsScript, world.lang)(msg, metadata, msgType);
            break;
        case "TbJsFilterNode":
            relations = [compile(world.lang === "TBEL" ? cfg.tbelScript : cfg.jsScript, world.lang)(msg, metadata, msgType) ? "True" : "False"];
            break;
        case "TbTransformMsgNode":
            out = compile(world.lang === "TBEL" ? cfg.tbelScript : cfg.jsScript, world.lang)(msg, metadata, msgType);
            relations = ["Success"];
            break;
        case "TbMsgAttributesNode": {
            if (msgType !== "POST_ATTRIBUTES_REQUEST") {
                world.failures.push(node.name + ": unsupported msg type " + msgType);
                relations = ["Failure"];
                break;
            }
            const scope = attrsOf(world, device)[cfg.scope];
            let changed = false;
            for (const [k, v] of Object.entries(msg)) {
                if (scope[k] !== v) changed = true;
                if (!cfg.updateAttributesOnlyOnValueChange || scope[k] !== v) scope[k] = v;
            }
            if (cfg.scope === "SHARED_SCOPE" && cfg.notifyDevice && (changed || !cfg.updateAttributesOnlyOnValueChange)) {
                world.pushes.push({device, data: Object.assign({}, msg)});
            }
            relations = ["Success"];
            break;
        }
        case "TbCreateAlarmNode": {
            const key = device + "/" + cfg.alarmType;
            const details = script("alarmDetailsBuild")(msg, metadata, msgType);
            const ts = Number(metadata.ts);
            if (world.alarms[key] && world.alarms[key].status === "ACTIVE") {
                world.alarms[key].details = details;
                out = {msg: world.alarms[key], metadata, msgType: "ALARM"};
                relations = ["Updated"];
            } else {
                world.alarms[key] = {type: cfg.alarmType, severity: cfg.severity, status: "ACTIVE",
                    createdTime: ts, startTs: ts, details};
                out = {msg: world.alarms[key], metadata, msgType: "ALARM"};
                relations = ["Created"];
            }
            break;
        }
        case "TbClearAlarmNode": {
            const key = device + "/" + cfg.alarmType;
            const alarm = world.alarms[key];
            if (alarm && alarm.status === "ACTIVE") {
                alarm.status = "CLEARED";
                alarm.clearTs = Number(metadata.ts);
                out = {msg: alarm, metadata, msgType: "ALARM"};
                relations = ["Cleared"];
            } else {
                relations = ["False"];
            }
            break;
        }
        case "TbRestApiCallNode":
            world.telegram.push({url: cfg.restEndpointUrlPattern, body: msg});
            relations = ["Success"];
            break;
        default:
            throw new Error("no model for " + type);
    }
    for (const rel of relations) {
        for (const l of links.filter((c) => c.fromIndex === index && c.type === rel)) {
            run(world, l.toIndex, JSON.parse(JSON.stringify(out.msg)), Object.assign({}, out.metadata), out.msgType);
        }
    }
}

function post(world, device, ts, msgType, msg) {
    run(world, chain.metadata.firstNodeIndex, msg, {deviceName: device, deviceType: "cold-unit", ts: String(ts)}, msgType);
}
const telemetry = (w, d, ts, m) => post(w, d, ts, "POST_TELEMETRY_REQUEST", m);
const T0 = 1765000000000;

function suite(lang) {
    // --- temperature ------------------------------------------------------------
    let w = makeWorld(lang);
    Object.assign(attrsOf(w, "fridge-1").SHARED_SCOPE, {temp_max: 5.0, temp_delay_s: 15, door_max_s: 20});
    telemetry(w, "fridge-1", T0, {temperature: 4.2, humidity: 60, door_open: false, sensor_ok: true});
    check(Object.keys(w.alarms).length === 0, lang + " normal: no alarm");
    telemetry(w, "fridge-1", T0 + 30000, {temperature: 7.5, door_open: false, sensor_ok: true});
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.breach_since === T0 + 30000, lang + " breach_since stored");
    telemetry(w, "fridge-1", T0 + 35000, {temperature: 7.6, door_open: false, sensor_ok: true});
    telemetry(w, "fridge-1", T0 + 40000, {temperature: 7.7, door_open: false, sensor_ok: true});
    check(!w.alarms["fridge-1/HighTemperature"], lang + " no alarm before 15 s");
    telemetry(w, "fridge-1", T0 + 45000, {temperature: 7.8, door_open: false, sensor_ok: true});
    check(w.alarms["fridge-1/HighTemperature"] && w.alarms["fridge-1/HighTemperature"].status === "ACTIVE", lang + " alarm at 15 s");
    check(w.telegram.length === 1, lang + " one telegram on create");
    const text = w.telegram.length ? w.telegram[0].body.text : "";
    check(text.includes("ALARM HighTemperature on fridge-1"), lang + " telegram title: " + text);
    check(text.includes("Above the limit for 15") && text.includes("limit 5"), lang + " telegram detail: " + JSON.stringify(text));
    check(w.telegram.length && w.telegram[0].body.chat_id === "TELEGRAM_CHAT_ID", lang + " chat id placeholder");
    telemetry(w, "fridge-1", T0 + 50000, {temperature: 7.9, door_open: false, sensor_ok: true});
    check(w.telegram.length === 1, lang + " no telegram on update");
    telemetry(w, "fridge-1", T0 + 55000, {temperature: null, door_open: false, sensor_ok: false});
    check(w.alarms["fridge-1/HighTemperature"].status === "ACTIVE", lang + " sensor failure does not clear");
    telemetry(w, "fridge-1", T0 + 60000, {temperature: 4.0, door_open: false, sensor_ok: true});
    check(w.alarms["fridge-1/HighTemperature"].status === "CLEARED", lang + " cleared when back to normal");
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.breach_since === 0, lang + " breach_since reset");
    check(w.telegram.length === 2 && w.telegram[1].body.text.startsWith("CLEARED HighTemperature on fridge-1 after 15"),
        lang + " cleared telegram: " + (w.telegram[1] ? w.telegram[1].body.text : ""));
    // a short spike shorter than the delay never alarms
    telemetry(w, "fridge-1", T0 + 70000, {temperature: 6.0, door_open: false, sensor_ok: true});
    telemetry(w, "fridge-1", T0 + 75000, {temperature: 4.0, door_open: false, sensor_ok: true});
    check(w.telegram.length === 2, lang + " short spike ignored");

    // --- replayed buffer data and out-of-order readings --------------------------------
    const before = w.telegram.length;
    telemetry(w, "fridge-1", T0 + 80000, {temperature: 9.0, door_open: false, sensor_ok: true, backfill: true});
    telemetry(w, "fridge-1", T0 + 100000, {temperature: 9.0, door_open: false, sensor_ok: true, backfill: true});
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.breach_since === 0 && w.telegram.length === before,
        lang + " backfill readings ignored by the alarm logic");
    telemetry(w, "fridge-1", T0 + 200000, {temperature: 7.0, door_open: false, sensor_ok: true});
    telemetry(w, "fridge-1", T0 + 150000, {temperature: 4.0, door_open: false, sensor_ok: true});
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.breach_since === T0 + 200000,
        lang + " out-of-order reading does not reset a running breach");
    telemetry(w, "fridge-1", T0 + 205000, {temperature: 4.0, door_open: false, sensor_ok: true});

    // --- freezer with no shared attributes: defaults -15 C / 15 s -----------------
    telemetry(w, "freezer-1", T0, {temperature: -18.0, door_open: false, sensor_ok: true});
    telemetry(w, "freezer-1", T0 + 5000, {temperature: -10.0, door_open: false, sensor_ok: true});
    telemetry(w, "freezer-1", T0 + 21000, {temperature: -10.0, door_open: false, sensor_ok: true});
    check(w.alarms["freezer-1/HighTemperature"] && w.alarms["freezer-1/HighTemperature"].status === "ACTIVE", lang + " freezer default threshold");
    check(w.telegram[w.telegram.length - 1].body.text.includes("limit -15"), lang + " freezer default in text");

    // --- door ---------------------------------------------------------------------
    w = makeWorld(lang);
    Object.assign(attrsOf(w, "fridge-1").SHARED_SCOPE, {temp_max: 5.0, temp_delay_s: 15, door_max_s: 20});
    telemetry(w, "fridge-1", T0, {temperature: 4.0, door_open: true, sensor_ok: true});
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.door_since === T0, lang + " door_since stored");
    telemetry(w, "fridge-1", T0 + 15000, {temperature: 4.0, door_open: true, sensor_ok: true});
    check(!w.alarms["fridge-1/DoorOpen"], lang + " door: no alarm at 15 s");
    telemetry(w, "fridge-1", T0 + 20000, {temperature: 4.0, door_open: true, sensor_ok: true});
    check(w.alarms["fridge-1/DoorOpen"] && w.alarms["fridge-1/DoorOpen"].severity === "MAJOR", lang + " door alarm at 20 s");
    check(w.telegram.length === 1 && /Door open for 20(\.0)? s \(limit 20 s\)/.test(w.telegram[0].body.text),
        lang + " door telegram: " + (w.telegram[0] ? w.telegram[0].body.text : ""));
    telemetry(w, "fridge-1", T0 + 26000, {temperature: 4.0, door_open: false, sensor_ok: true});
    check(w.alarms["fridge-1/DoorOpen"].status === "CLEARED", lang + " door alarm cleared");
    check(attrsOf(w, "fridge-1").SERVER_SCOPE.door_since === 0, lang + " door_since reset");

    // --- threshold sync -----------------------------------------------------------
    w = makeWorld(lang);
    Object.assign(attrsOf(w, "fridge-1").SHARED_SCOPE, {temp_max: 5.0});
    post(w, "fridge-1", T0, "POST_ATTRIBUTES_REQUEST", {temp_max_req: 4.04, fw_build: 1});
    check(attrsOf(w, "fridge-1").SHARED_SCOPE.temp_max === 4.0, lang + " sync: shared temp_max = 4.0");
    check(w.pushes.length === 1 && w.pushes[0].data.temp_max === 4.0, lang + " sync pushed to gateway");
    check(attrsOf(w, "fridge-1").CLIENT_SCOPE.temp_max_req === 4.04, lang + " client attr saved");
    post(w, "fridge-1", T0 + 1000, "POST_ATTRIBUTES_REQUEST", {temp_max_req: 4.0});
    check(w.pushes.length === 2, lang + " repeated report: pushed again (confirms the node's pending change)");
    post(w, "fridge-1", T0 + 2000, "POST_ATTRIBUTES_REQUEST", {temp_max_req: 20});
    post(w, "fridge-1", T0 + 3000, "POST_ATTRIBUTES_REQUEST", {fw_state: "UPDATED"});
    check(attrsOf(w, "fridge-1").SHARED_SCOPE.temp_max === 4.0 && w.pushes.length === 2, lang + " out of range / unrelated ignored");

    // --- AI and offline -----------------------------------------------------------
    w = makeWorld(lang);
    telemetry(w, "freezer-1", T0, {anomaly_score: 0.91, ai_event: "slow_recovery"});
    check(w.alarms["freezer-1/AnomalyDetected"] && w.alarms["freezer-1/AnomalyDetected"].severity === "WARNING", lang + " AI alarm");
    check(w.telegram.length === 1 && w.telegram[0].body.text.includes("AI event slow_recovery, score 0.91"), lang + " AI telegram");
    telemetry(w, "freezer-1", T0 + 600000, {anomaly_score: 0.2});
    check(w.alarms["freezer-1/AnomalyDetected"].status === "CLEARED", lang + " AI alarm cleared");
    post(w, "fridge-1", T0, "INACTIVITY_EVENT", {});
    check(w.alarms["fridge-1/NodeOffline"] && w.alarms["fridge-1/NodeOffline"].status === "ACTIVE", lang + " offline alarm");
    post(w, "fridge-1", T0 + 5000, "ACTIVITY_EVENT", {});
    check(w.alarms["fridge-1/NodeOffline"].status === "CLEARED", lang + " offline cleared");
    check(w.telegram.some((t) => t.body.text.includes("No data from this unit")), lang + " offline telegram");
    telemetry(w, "freezer-1", T0 + 10000, {node_online: false});
    check(w.alarms["freezer-1/NodeOffline"] && w.alarms["freezer-1/NodeOffline"].status === "ACTIVE", lang + " node_online:false alarm");
    telemetry(w, "freezer-1", T0 + 20000, {node_online: true});
    check(w.alarms["freezer-1/NodeOffline"].status === "CLEARED", lang + " node_online:true clears");

    check(w.failures.length === 0, lang + " no node failures: " + w.failures.join("; "));
}

// Graph sanity: every connection points at a real node, every switch relation is wired.
for (const l of links) check(nodes[l.fromIndex] && nodes[l.toIndex], "connection indices valid");
const wanted = {"Evaluate temperature": ["Breach started", "Alarm", "Back to normal", "Normal"],
    "Evaluate door": ["Door opened", "Alarm", "Door closed", "Closed"], "Evaluate AI result": ["Anomaly", "No anomaly"],
    "Evaluate node_online": ["Offline", "Online"]};
nodes.forEach((n, i) => {
    for (const rel of wanted[n.name] || []) check(links.some((l) => l.fromIndex === i && l.type === rel), n.name + " wires " + rel);
});

suite("JS");
suite("TBEL");
console.log((failures === 0 ? "PASS" : "FAIL") + " rule chain: " + checks + " checks, " + failures + " failed");
process.exit(failures === 0 ? 0 : 1);
