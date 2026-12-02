# Oppgaveliste for Member 2 (Member B – Gateway & interfaces)

Basert på Tech Spec v2.1 (`/mnt/project-files/specs/TechSpec_v2.1.pdf`, identisk med v2) og repoet `JimmyBoboo/IoT_MonitoringSystem` per 2. desember 2026 (commit `32e7349`).

## Hva spec-en gir Member B (seksjon 11)

| Område | Oppgaver |
| --- | --- |
| Firmware | Node-webserver **T07** i `web_server.cpp`, bygget på A sin WiFi-modul |
| Gateway | `serial_reader`, MQTT Gateway API, `command_router`, SQLite-`buffer` (**T08**), lokalt panel (**T10**), AI-anomalideteksjon (**T09**) |
| CoreIOT | Device profile `cold-unit`, template og dashboards (**T11**), hendelseslogg (**N06**, bonus) |
| Poeng | 1.0 × 5 = 5.0 (+ N06 bonus 1.0) |
| Testcaser | TC1, TC5, TC6, TC7, TC10 (T09-evaluering) |
| Rapport | Kapittel 1 (≥ 5 referanser), egne deler av kap. 3–4, kapittel 6, README, tabell for oppgavefordeling |
| Demovideo | Manus og fortelling |

## Status i repoet

**Ferdig**
- Mappestruktur og modulnavn som i spec 7.3–7.5 (`gateway/*.py`, `firmware/node`, `firmware/receiver`).
- Meldingsformatet (seksjon 6) er fryst i `docs/message-format.md` og `protocol.h` (20/12 bytes med `static_assert`).
- `gateway/nodes.yaml` med `fridge-1` og `freezer-1`, `.env.example`, `requirements.txt`.
- `simulator/serial_sim.py` som skriver ut tre telemetrilinjer.

**Ikke gjort** – alle B-moduler er tomme (`NotImplementedError`), og `web_server.cpp` er en TODO. `gateway/app.py` avslutter med vilje. Ingenting kobler seg til CoreIOT ennå.

## Oppgaver i rekkefølge

Datoene følger byggekalenderen i README (levering 10. desember).

### 1. Nå / 3. desember – grunnmur (uke 12 i spec)
1. **Bekreft Gateway API-topics mot CoreIOT** med et lite Python-testskript (risiko «CoreIOT Gateway API differs from ThingsBoard»). Lag en gateway-enhet i CoreIOT og legg tokenet i `gateway/.env`.
2. **T11: Device profile `cold-unit`**, én dashboard-template og første dashboard (temperatur, fuktighet, dør per enhet).
3. **Utvid simulatoren** så den skriver linjer kontinuerlig hvert 30. sekund for begge noder, med dør-hendelser og en «feil»-modus (varm sensor, døra står åpen). Den trengs til både T08-testing og T09.
4. **T08: `serial_reader`** – `load_nodes()` fra `nodes.yaml`, `parse_line()` som validerer felt og legger på `device_name`. Les fra serieport eller fra simulatoren via stdin/pipe.
5. **T08: `coreiot_client`** – paho-mqtt 2.x, én tilkobling med gateway-token; `publish_connect`, `publish_telemetry` (med `ts` når den finnes), `publish_client_attributes`, `publish_disconnect`.
6. Koble det sammen i `app.py`: simulator → serial_reader → coreiot_client → dashboard.
7. Send T15-spørsmålet til foreleseren (felles oppgave).

### 2. 4.–5. desember – ende-til-ende (uke 13)
8. **T08: abonner** på `v1/gateway/attributes` (terskler, OTA-varsel) og `v1/gateway/rpc` (silence alarm).
9. **T08: `liveness`** – merk node offline etter 90 s uten data og send `v1/gateway/disconnect` (trengs for A sin TC9).
10. **T10: skjelett for lokalt panel** (Flask) – alle enheter og siste verdier.
11. Ende-til-ende med ekte noder sammen med A: node → receiver → gateway → dashboard.
12. **Start 24-timers datalogging** (kveld 4. desember) – gatewayen må lagre alle avlesninger lokalt (SQLite/CSV) så T09 har treningsdata 8. desember.

### 3. 6.–7. desember – kommandoer og offline (uke 14)
13. **T08: `command_router`** – `next_cmd_seq`, `build_command` (JSON-linje som i seksjon 6), vent på ack med samme `cmd_seq`, prøv én gang til, rapporter feil. Rut `set_config` når `temp_max`/`temp_delay_s`/`door_max_s` endres i CoreIOT, `silence_alarm` fra RPC, `start_ota` fra OTA-varselet (A eier OTA-flyten, du eier reléet i gatewayen).
14. **Config report (`msg_type` 3)** → publiser `temp_max_req` som client attribute, og `fw_build`/`fw_state`. Det er dette A sin RuleChain-synk (T12) lytter på.
15. **T08: `buffer`** – SQLite-tabeller for avlesninger og ventende kommandoer; legg i kø når MQTT er nede, last opp med opprinnelige tidsstempler ved reconnect.
16. **T10: lokalt panel ferdig** – historikk, terskelkontroll og alarm-silence-knapp som virker uten internett; endringer offline køes og synkes.
17. **T07: node-webserver** i `web_server.cpp` – side på `http://<node-ip>/` med temperatur, fuktighet, dør og terskler; JSON-endepunkt som siden poller; endring av `temp_max` krever PIN (`WEB_PIN`), lagres og sendes som config report. Kall kun `wifi_link_init()`; ikke rør radioen.
18. Sjekk at samme terskel vises på node, panel og CoreIOT (felles mål for uka).

### 4. 8.–9. desember – AI, bonus og tester (uke 15)
19. **T09: `anomaly`** – 10-minutters vinduer med features: snitt og stigning for temperatur, gjenopprettingstid etter at døra lukkes, antall og lengde på døråpninger, avvik fra samme times snitt. Én Isolation Forest per enhet, z-score som baseline. Send `anomaly_score` (0–1) og `ai_event` (`slow_recovery` / `unusual_door_pattern`) som telemetri. Lag en treningsnotebook (bevis for rapporten).
20. **TC10** – spill av innspilte data med injiserte feil (kjøleskap av i 20 min, dør på gløtt, varm sensor); rapporter deteksjonsrate og falske alarmer mot baseline.
21. **N06: hendelsesside** (egen side, ikke i panelet) – åpne hendelse ved alarm eller `ai_event`, spor toppverdi, lukk ved klarering; lagre enhet, type, start, slutt, topp; CSV-eksport.
22. **Kjør TC1, TC5, TC6, TC7** og ta skjermbilder/mål tid.
23. Manus og fortelling til demovideoen.

### 5. 10. desember – rapport og levering (uke 16)
24. Rapport kapittel 1 med minst 5 referanser, egne deler av kapittel 3–4 (inkl. 3.5 for T09), kapittel 6.
25. README som brukerveiledning, tabell for oppgavefordeling (50/50).
26. Notér bruk av AI-verktøy underveis (rapporten må oppgi omfanget).

## Ting å avklare med Member A

- **Seriell JSON for ack, config report og dør-hendelse** er ikke definert i seksjon 6 – kun telemetri og kommando. Bli enige om f.eks. `{"node_id":1,"type":"ack","seq":77}` og `{"node_id":1,"type":"config_report","temp_max":4.0,...}` før dere koder hver deres side.
- **Hvilke data T07-siden kan lese** – `sensor.h` eksponerer bare `sensor_init()`/`sensor_tick()`. Du trenger getters (temp, fuktighet, dør, `temp_max`) og en funksjon for å sende config report via ESP-NOW.
- Hvordan OTA-varselet ser ut fra CoreIOT (hvilke shared attributes) så gatewayen vet når den skal sende `start_ota`.

## Småting i repoet

- `requirements.txt` mangler `pyyaml` (for `nodes.yaml`) og trolig `python-dotenv`, `numpy`/`pandas` for T09.
- Gateway og node-webserver bør ligge på egne grener med pull requests som A reviewer (spec: «commits from both members», gjensidig review).
