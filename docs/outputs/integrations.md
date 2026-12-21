---
layout: page
title: Integrations
permalink: /output/integrations
parent: Outputs
nav_order: 5
---

# Integrations

ESPGeiger exposes radiation data through several channels (MQTT, Webhook, JSON endpoint). This page shows how to connect these to common monitoring and automation platforms.

## JSON Endpoint

`GET /json` on the device returns the live readings as one JSON object, for example:

```json
{"ut":66080,"c":30.00,"c5":26.19,"c15":27.55,"s":0.1714,"cs":0.50,"r":175.00,"tc":29099,"mem":22447,"rssi":-69,"tube":1,"sat":0,"warn":0,"alert":0,"health":"ok","hv":394,"hv_fault":0,"t":20.78,"tu":0,"h":48.20,"p":1027.40}
```

Every field is listed in the [/json reference](/dev/http-endpoints#json).

## GeigerLog

[GeigerLog](https://sourceforge.net/projects/geigerlog/) is a free cross-platform log/plot tool for Geiger counters. ESPGeiger exposes a GeigerLog-compatible endpoint at `/lastdata` that works with GeigerLog's built-in **WiFiServer** device (the one that polls a device URL).

### Configure GeigerLog

1. In GeigerLog open **Device > WiFiServer > Config WiFiServer Device**.
2. Set the IP address and port to the ESPGeiger device (port `80`).
3. Point the data URL at `/lastdata`.
4. Save, then connect the WiFiServer device.

The `/lastdata` endpoint returns a single comma-separated line in GeigerLog's 12-variable order. Fields the device can't provide are left empty:

```
22.50, 0.37, 21.90, , 21.40, , , , 24.50, 1013.00, 48.00, 0.0720
```

| Position | GeigerLog variable | ESPGeiger value |
|---|---|---|
| 1 | CPM | Current CPM |
| 2 | CPS | Current CPS |
| 3 | CPM1st | 5-minute CPM |
| 5 | CPM2nd | 15-minute CPM |
| 9 | Temp | Temperature, if an environment sensor is fitted |
| 10 | Press | Pressure, if fitted |
| 11 | Humid | Humidity, if fitted |
| 12 | Xtra | HV in volts (builds with HV feedback: ESPGeiger-HW, ESPGeiger-HW32, `*_hv`), otherwise dose rate in µSv/h |

Positions 4, 6, 7 and 8 (CPS1st / CPS2nd / CPM3rd / CPS3rd) are always empty.

### Notes

* Polling is driven by GeigerLog - ESPGeiger responds on each request, so cadence is whatever you configure on the GeigerLog side.
* The endpoint is always available; there is no toggle in the ESPGeiger portal.
* Environment fields appear only when a sensor is detected; otherwise those positions stay empty.

## Prometheus (native `/metrics`)

ESPGeiger exposes a native [Prometheus text exposition](https://prometheus.io/docs/instrumenting/exposition_formats/) endpoint at `/metrics`. No proxy or exporter needed.

### Scrape config

```yaml
# prometheus.yml
scrape_configs:
  - job_name: espgeiger
    metrics_path: /metrics
    scrape_interval: 30s
    static_configs:
      - targets:
          - 192.168.1.100   # your device(s)
          - 192.168.1.101
```

For automatic discovery, each device advertises a `_geiger._tcp` mDNS service on port 80 (alongside the standard `_http._tcp`), so you can point your service-discovery layer at `_geiger._tcp` to find every ESPGeiger on the network.

A sample and the list of metrics are in the [/metrics reference](/dev/http-endpoints#metrics).

### Label model

Operational metrics carry only `chipid` - a stable device ID that never changes. Friendly name, model and firmware version live in the separate `device_info` metric. This means:

* Renaming a device in the portal does **not** fork its historical time series.
* Dashboard joins use `on(chipid) group_left(name)` to bring in the friendly name.

### PromQL examples

```promql
# Current CPM with friendly name as legend
geiger_cpm{window="1m"} * on(chipid) group_left(name) device_info

# Dose rate averaged over 1 hour
avg_over_time(geiger_usv_per_hour[1h])
  * on(chipid) group_left(name) device_info

# Devices that haven't reported in 5 min
time() - timestamp(geiger_cpm{window="1m"}) > 300
```

An alert goes in a Prometheus rule file:

{% raw %}
```yaml
groups:
  - name: espgeiger
    rules:
      # Any device over 1 µSv/h, averaged over 5 min
      - alert: RadiationHigh
        expr: avg_over_time(geiger_usv_per_hour[5m]) > 1
        labels:
          severity: warning
        annotations:
          summary: "{{ $labels.chipid }} dose rate sustained above 1 µSv/h"
```
{% endraw %}

### Notes

* The endpoint is always available; there is no toggle in the portal. In [safe mode](/configuration/safemode) the counting metrics and the histogram are left out.
* Histogram bucket boundaries are powers of two starting at 64 µs (inter-pulse interval). The top bucket is `+Inf`.
* `geiger_lifetime_clicks_total` is a Prometheus counter (monotonically increasing); use `rate()` for click rate.

## InfluxDB via Telegraf

[Telegraf](https://www.influxdata.com/time-series-platform/telegraf/) can poll `/json` and write to InfluxDB. Add one `field` block per [JSON field](#json-endpoint) you want:

```toml
[[inputs.http]]
  urls = ["http://192.168.1.100/json"]
  data_format = "json_v2"
  name_override = "espgeiger"
  [[inputs.http.json_v2]]
    [[inputs.http.json_v2.field]]
      path = "c"
      rename = "cpm"
      type = "float"
    [[inputs.http.json_v2.field]]
      path = "s"
      rename = "usv_h"
      type = "float"

[[outputs.influxdb_v2]]
  urls = ["http://influxdb:8086"]
  token = "YOUR_TOKEN"
  organization = "your-org"
  bucket = "radiation"
```

## Node-RED

Node-RED can poll the JSON endpoint and route data anywhere:

```json
[
  {
    "id": "poll",
    "type": "inject",
    "repeat": "60",
    "topic": "",
    "payload": "",
    "payloadType": "date"
  },
  {
    "id": "http",
    "type": "http request",
    "method": "GET",
    "url": "http://192.168.1.100/json",
    "ret": "obj"
  }
]
```

Wire `poll -> http -> your destination` (MQTT, database, dashboard, webhook, etc.).

## Home Assistant

If using MQTT with Home Assistant autodiscovery enabled, ESPGeiger sensors appear automatically. See [Home Assistant](/output/ha) for details.

For REST polling without MQTT:

{% raw %}
```yaml
# configuration.yaml
rest:
  - resource: http://192.168.1.100/json
    scan_interval: 30
    sensor:
      - name: "Radiation CPM"
        value_template: "{{ value_json.c }}"
        unit_of_measurement: "CPM"
      - name: "Radiation uSv/h"
        value_template: "{{ value_json.s }}"
        unit_of_measurement: "µSv/h"
      - name: "ESPGeiger WiFi RSSI"
        value_template: "{{ value_json.rssi }}"
        unit_of_measurement: "dBm"
        device_class: "signal_strength"
      - name: "ESPGeiger Free Heap"
        value_template: "{{ value_json.mem }}"
        unit_of_measurement: "B"
```
{% endraw %}

## Grafana Dashboard

Once data is in Prometheus or InfluxDB, Grafana can chart it. For Prometheus, start from the [PromQL examples](#promql-examples) above, for example `geiger_cpm{window="1m"}`.
