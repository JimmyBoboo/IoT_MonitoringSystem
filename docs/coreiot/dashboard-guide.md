# CoreIOT-dashbord (T11)

Dashbordet ligger i `coreiot/dashboard/cold_units_dashboard.json`. Det er én fil med to visninger:

- **Cold units** (start): tabell over alle enheter med profilen `cold-unit` (online, temperatur, `temp_max`, fuktighet, dør, sensor, AI-score og AI-hendelse) og en alarmtabell.
- **Enhetsvisning** (malen): åpnes fra en rad i tabellen. Viser temperaturgraf, graf for fuktighet og AI-score, og et skjema for tersklene `temp_max`, `temp_delay_s` og `door_max_s`.

Begge enhetene bruker den samme enhetsvisningen, så fridge-1 og freezer-1 kommer fra én mal (T11 «both units from one template»). Nye enheter med profilen `cold-unit` dukker opp av seg selv.

## Importere

1. Logg inn på app.coreiot.io → **Dashboards** → **+** → **Import dashboard**.
2. Velg `coreiot/dashboard/cold_units_dashboard.json` → **Import**.
3. Åpne «Cold units». Begge enhetene skal stå i tabellen hvis gatewayen har sendt data.

Får du feil om widget-typer ved import, send meg feilmeldingen.

## Teste

- **Verdier og historikk (FR8):** kjør gatewayen. Tabellen oppdateres, og grafene i enhetsvisningen viser de siste 6 timene.
- **Terskel fra dashbordet (TC7):** åpne fridge-1 → endre `temp_max` i «Thresholds» → **Save**. Gatewayen skal vise `command -> receiver {"cmd":"set_config",...}`, og panelet og nodens nettside skal vise ny verdi.
- **Alarmer:** RuleChain-alarmene (HighTemperature, DoorOpen, NodeOffline, AnomalyDetected) dukker opp i alarmtabellen. Bra å filme for TC3/TC4.

## Pensum (Chou)

Dashbordet er **Collect** (tidsseriene som lagres i skyen) og **Do** (en applikasjon der driftspersonalet ser alle enheter og endrer terskler ett sted).
