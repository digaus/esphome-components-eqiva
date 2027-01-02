# ESPHome components for eQ-3 eqiva Bluetooth Smart locks

[![Live demo](https://img.shields.io/badge/live%20demo-web%20UI-2ea44f)](https://digaus.github.io/esphome-components-eqiva/demo/?set=finger+fw+homekit+demo+live) [![ESPHome](https://img.shields.io/badge/ESPHome-tested%202026.12-18bcf2)](https://esphome.io) [![Web UI demo](https://github.com/digaus/esphome-components-eqiva/actions/workflows/pages.yml/badge.svg)](https://github.com/digaus/esphome-components-eqiva/actions/workflows/pages.yml) [![License](https://img.shields.io/badge/license-ESPHome%20License-blue)](LICENSE)

Control an eQ-3 eqiva Bluetooth Smart door lock from an ESP32 with [ESPHome](https://esphome.io): lock, unlock
and open it, pair it with its key card, manage its users and schedules, read its log - from Home Assistant or
from a web UI that runs on the ESP itself. A Shelly BLU Door/Window sensor can tell the ESP whether the door is
closed (night lock), and an optional fingerprint sensor can open the door.

<table align="center">
<tr><th>Lock</th><th>Dark mode</th></tr>
<tr>
<td><img src="web_ui/screenshots/lock.png" width="300" alt="Lock tab"></td>
<td><img src="web_ui/screenshots/lock-dark.png" width="300" alt="Lock tab in dark mode"></td>
</tr>
</table>

<p align="center">
<b><a href="https://digaus.github.io/esphome-components-eqiva/demo/?set=finger+fw+homekit+demo+live">▶ Try the live demo</a></b><br>
<sub>simulated device, runs in your browser</sub>
</p>

[Features](#features) · [Quick start](#quick-start) · [Web UI](#web-ui) · [Configuration](#configuration-reference) · [Examples](#examples) · [Development](#development)

## Features

- **Lock control:** lock, unlock, open (pull the latch), status with battery warning; pending open/unlock
  commands expire after `command_timeout`.
- **Pairing with the key card:** the lock's MAC address is taken from the card's QR code; `on_pair_success`
  stores MAC, user id and user key for the next connects.
- **Power modes** `fast` / `balanced` / `eco` to save the lock's battery, switchable at runtime.
- **Lock administration:** user list, rename users, set their rights (blocked / timed / permanent / admin),
  remove users, per-user access times (week programs), auto-relock mode and program, mounting options.
- **Lock log:** read the log on request, `on_log_entry` for every new entry (e.g. as a Home Assistant event),
  text sensors with the last entry and the log pages.
- **Access entries:** `eqiva_access` gives every opener the ESP checks itself (fingerprint, Home Assistant user)
  its own rights - permanent, timed with an own week program, or blocked.
- **Door sensor:** `shelly_dw` reads a Shelly BLU Door/Window (BTHome v2, unencrypted), MAC changeable at runtime.
- **Apple Home:** `homekit_lock` shows the lock directly in Apple Home, without Home Assistant or a bridge in
  between, optionally with a doorbell button and an outlet with its measured values.
- **Matter:** `matter_lock` makes the lock a Matter door lock, e.g. for Apple Home, with the automatic locking that is
  set in the app, and optionally with the door sensor, a doorbell button and an outlet with its measured values.
- **Web UI** ([`web_ui/eqiva-ui.js`](web_ui/eqiva-ui.js)) embedded in the firmware: lock control with an animated
  lock, pairing wizard, users and access times, schedules (night lock of the ESP, auto-relock of the lock),
  log, door sensor, mounting, fingerprints with their rights and access times, and firmware updates. English and
  German, light and dark mode.

## How it works

```mermaid
flowchart LR
  HA["Home Assistant"] -- "native API" --> ESP["ESP32 + ESPHome<br/>eqiva_key_ble"]
  B["Browser<br/>web UI"] -- "HTTP + SSE" --> ESP
  A["Apple Home"] -- "HomeKit (HAP)" --> ESP
  M["Matter app<br/>e.g. Apple Home"] -- "Matter (IPv6)" --> ESP
  ESP -- "BLE, AES-128" --> L["eQ-3 eqiva lock"]
  S["Shelly BLU Door/Window"] -- "BTHome v2" --> ESP
  F["Fingerprint sensor"] -- "UART" --> ESP
```

One ESP can serve several locks; each lock needs one BLE connection slot of the ESP.

## Requirements

- ESP32 with Bluetooth LE. Each lock needs one BLE connection slot of the ESP.
- ESPHome (tested with 2026.11 and 2026.12) with the ESP-IDF framework.
- An eQ-3 eqiva Bluetooth Smart lock and its key card (for pairing).
- Optional: Shelly BLU Door/Window with BTHome encryption switched off.
- Only for `matter_lock`: an ESP32-S3 with at least 8 MB flash, and IPv6 in the local network. An ESP32-C3 with 4 MB
  might work with fewer features, see [`matter_lock`](#matter_lock).
- Optional: a fingerprint sensor supported by ESPHome's
  [`fingerprint_grow`](https://esphome.io/components/fingerprint_grow/) (e.g. R503).

## Quick start

1. Add the components to your YAML:
   ```yaml
   external_components:
     - source: github://digaus/esphome-components-eqiva
   ```
2. Start from one of the examples: [`example.yaml`](example.yaml) (lock control and pairing) or
   [`example_web_ui.yaml`](example_web_ui.yaml) (everything, with the web UI). Put the secrets they use into
   your `secrets.yaml` and flash the ESP.
3. Pair the lock (next section).

### Pairing

For connecting we need the lock's MAC address, a user id and a user key. User id and user key are created by
the lock while pairing, for which we need the **card key**: the content of the QR code on the key card,
`M` + 12 hex digits lock MAC + `K` + 32 hex digits key. Pairing takes the lock MAC from the card key.

With the web UI: open the ESP's web page; the setup wizard asks for the card key and guides through pairing.

Without the web UI:
1. Start pairing on the lock (hold the open button for 5 seconds).
2. Enter the card key (scan the QR code of the card and copy the result) into "Pairing Card Key".
3. Press "Pair".
4. The ESP pairs; `on_pair_success` stores MAC, user id and user key for the next connects. Without
   `on_pair_success`: copy the values shown by the "Mac Address", "Current User ID" and "Current User Key"
   text sensors to the respective inputs.

If a pairing fails, press "Connect" to continue with the stored lock. Configs from before the card-key pairing
that pass `mac_address:` to `eqiva_key_ble.pair` keep working: the option is deprecated (warning at validation)
and only used when the card key contains no MAC.

## Web UI

[`web_ui/eqiva-ui.js`](web_ui/eqiva-ui.js) is a single JavaScript file that ESPHome's web server (version 3)
embeds and serves instead of its own entity table. It talks to the ESP like ESPHome's own page (state events
from `/events`, commands as `POST /<domain>/<name>/<action>`), so it needs no internet and no Home Assistant.
It replaces the old `www.js` / `style.css` of this repository, which were removed.

Installation: copy `web_ui/eqiva-ui.js` next to your YAML (Home Assistant: `/config/esphome/eqiva-ui.js`) and
configure the web server like this. With little flash left (4 MB boards) take
[`web_ui/eqiva-ui.min.js`](web_ui/eqiva-ui.min.js) instead: the same UI, minified, saves about 17 KB of flash.

```yaml
web_server:
  port: 80
  version: 3
  local: false        # do not embed ESPHome's own interface (about 78 KB of flash)
  js_url: ""          # load nothing from the internet
  js_include: eqiva-ui.js   # or eqiva-ui.min.js
  auth:               # recommended: the page can open the door
    username: !secret web_username
    password: !secret web_password
    type: digest
```

> [!IMPORTANT]
> Protect the page with `auth:` — it can open the door.

- **Languages and theme:** English and German, chosen by the browser language or under Settings -> General;
  light/dark/automatic in the header.
- **Firmware updates from the UI:** Settings -> Firmware. Upload a `.bin` (needs `ota: - platform: web_server`)
  or enter a base URL and press "Firmware Update" (needs `ota: - platform: http_request` and `http_request:`):
  the ESP loads `<url>.bin` and checks it against `<url>.md5`, a file that contains exactly the 32-character
  MD5 hash.

> [!WARNING]
> A firmware image contains your Wi-Fi credentials - do not host it publicly.

> [!NOTE]
> **Flash:** the UI takes about 63 KB (gzip), minified 46 KB; `homekit_lock` adds about 68 KB. [`example_web_ui.yaml`](example_web_ui.yaml) with every part
> (fingerprint sensor, access entries and both firmware update paths, but not `homekit_lock` and `matter_lock`) uses about 1.57 MB, 85.6 % of the
> 1.8 MB app partition of a 4 MB ESP32, which leaves about 260 KB for more components. Boards with 8 MB
> flash, the minified UI, or leaving out optional parts give more room.

### Entity names

The UI finds every part by the entity **name**: ESPHome's web server identifies entities by domain and name
only (the YAML `id:` never reaches the browser).

> [!IMPORTANT]
> Keep the names exactly as below - a renamed entity makes its part disappear.

Parts whose entities are missing are hidden, so a YAML without, for example, a door sensor simply shows no door
sensor. [`example_web_ui.yaml`](example_web_ui.yaml) contains all of them except Apple Home
([`example_homekit.yaml`](example_homekit.yaml)) and Matter ([`example_matter.yaml`](example_matter.yaml)).

<details>
<summary>Entity names per UI part (16 parts)</summary>

| Part | Entities (`domain/name`) | Shown when present |
|---|---|---|
| Lock | `lock/Lock`, `text_sensor/Lock State`, `text_sensor/Low Battery`, `text_sensor/Lock BLE State`, `button/Request Status`, `sensor/Lock Status Uptime`, `sensor/Uptime Sensor` | always |
| Connection | `text/Mac Address`, `number/User ID`, `text/User Key`, `text_sensor/Current User ID`, `button/Connect`, `button/Disconnect`, `button/Reset Lock Connection`, `select/Power Mode` | always |
| Pairing (wizard) | `text/Pairing Card Key`, `button/Pair` | both |
| Mounting | `select/Close Direction`, `select/Key Position`, `select/Turns`, `button/Save`, `text_sensor/Mount Options` | `select/Close Direction` and `button/Save` |
| Door sensor | `binary_sensor/Status`, `sensor/Shelly Battery`, `text/Shelly MAC` | `binary_sensor/Status` or `text/Shelly MAC` |
| Night lock (ESP) | `switch/Night Lock`, `time/Night Lock From`, `time/Night Lock Until`, `number/Night Lock Delay`, `binary_sensor/Night Lock Active` | `switch/Night Lock` |
| Auto-relock (lock) | `select/Auto-Relock Mode`, `text_sensor/Auto-Relock Program`, `time/Auto-Relock From`, `time/Auto-Relock Until`, `button/Refresh Auto-Relock Program`, `button/Save Auto-Relock Program` | `select/Auto-Relock Mode` |
| Users | `text_sensor/Users`, `text_sensor/ESP Rights`, `button/Refresh Users` | `text_sensor/Users` |
| User administration | `number/Admin User Slot`, `text/New User Name`, `select/New User Rights`, `button/Rename User`, `button/Set User Rights`, `button/Remove User`, `switch/Confirm Remove User` | `number/Admin User Slot` |
| Access times | `text_sensor/User Program`, `text/User Program Text`, `button/Read User Program`, `button/Save User Program` | `text_sensor/User Program`, `button/Read User Program` and `number/Admin User Slot` |
| Log | `text_sensor/Lock Log`, `text_sensor/Last Log Entry`, `button/Read Log`, `button/Show Log`, `switch/Log Auto Read` | `text_sensor/Lock Log` and `button/Show Log` |
| Finger rights (in the finger dialog) | `text_sensor/Access Entries`, `text_sensor/Access Program`, `text_sensor/Access Event`, `text/Access Key`, `select/Access Rights`, `text/Access Program Text`, `button/Save Access`, `button/Read Access` | all of them except `text_sensor/Access Event` (which adds the reason of a denied finger) |
| Apple Home | `text_sensor/HomeKit Setup`, `button/Restart HomeKit`, `button/Reset HomeKit`, `switch/HomeKit`, `switch/HomeKit Door Sensor`, `switch/HomeKit Pull Latch`, `switch/HomeKit Doorbell` | `text_sensor/HomeKit Setup` |
| Matter | `text_sensor/Matter Setup`, `text_sensor/Matter Pairing Code`, `binary_sensor/Matter Commissioning Window`, `button/Open Matter Commissioning`, `button/Matter Factory Reset`, `switch/Matter Door Sensor`, `switch/Matter Pull Latch`, `switch/Matter Doorbell`, `switch/Matter Battery Percent` | `text_sensor/Matter Setup` |
| Fingerprints | `text_sensor/Finger Event`, `text/Finger Names`, `number/Finger ID`, `number/Num Scans`, `button/Enroll`, `button/Cancel enroll`, `button/Remove finger`, `button/Remove all`, `sensor/Fingerprint Count`, `sensor/Fingerprint Capacity`, `sensor/Fingerprint Security Level`, `sensor/Fingerprint Last Finger ID`, `sensor/Fingerprint Last Confidence`, `select/State`, `select/Color`, `button/Set Color` | `text_sensor/Finger Event`, `number/Finger ID` and `button/Enroll` |
| Firmware | `text/Firmware URL`, `button/Firmware Update` (URL update); `ota: - platform: web_server` (upload, no entity) | either |

</details>

The night lock is run by the ESP: between "Night Lock From" and "Night Lock Until" it locks the door "Night
Lock Delay" seconds after the door was closed, and at "Night Lock From" it also locks a closed door
(From == Until means all day). Both automatic locks are skipped when the lock is connected and reports LOCKED; a lock
command from the web UI or Home Assistant is always sent. Without a door sensor keep the `shelly_dw:` block of the example and leave
"Shelly MAC" empty: the ESP then only locks once at "Night Lock From".

## Access entries

The lock only knows the ESP's own key, so its user rights and access times cannot restrict a finger that the
ESP checks. `eqiva_access` lets the ESP decide itself: every opener it checks - a fingerprint, a Home
Assistant user, later e.g. NFC or a PIN - gets an entry with its own rights, and the YAML asks the condition
`eqiva_access.allowed` before it sends `open`. [`example_web_ui.yaml`](example_web_ui.yaml) wires it to the
fingerprint sensor (a denied finger makes the sensor LED alternate green/red). The web UI edits the entries of
the fingers - rights and access times in a finger's dialog (Users tab); it has no list of all entries and edits
no other keys.

```yaml
eqiva_access:
  id: access_store     # optional; not "access" - that name clashes with the C function access()
  max_entries: 20
  entries:
    name: Access Entries
  program:
    name: Access Program
  event:
    name: Access Event

fingerprint_grow:
  on_finger_scan_matched:
    - if:
        condition:
          eqiva_access.allowed:
            key: !lambda 'return "finger:" + std::to_string(finger_id);'
            unknown: allow   # a finger without an entry opens as before
        then:
          - eqiva_key_ble.open:
```

<details>
<summary>Options of <code>eqiva_access</code> (4)</summary>

| Option | Default | Meaning |
|---|---|---|
| `max_entries` | `20` | Number of entries (1-50), each about 130 bytes of RAM and flash. Lowering it deletes the entries stored above the new limit at the next boot (logged as a warning). |
| `entries` | - | Text sensor: all entries `key=<P\|T\|B>` joined by `;`, e.g. `finger:1=P;finger:3=T;ha:dirk=B` (P permanent, T timed, B blocked). |
| `program` | - | Text sensor: one entry, published by `eqiva_access.request` and after every `eqiva_access.set`: `<key>=<P\|T\|B>: <program>`, e.g. `finger:3=T: Mo-Fr 0700-1800` (`none` for P and B), or `<key>=U: none` for a key without entry. |
| `event` | - | Text sensor: every check and error - `allowed:<key>`, `denied:<key>:<reason>` (reason `blocked`, `time`, `notime` or `unknown`), `error:<key>`. Characters a key may not contain show as `?`. |

</details>

<details>
<summary>Actions and condition of <code>eqiva_access</code> (5)</summary>

All take an optional `id:`; all values except `unknown` can be templated with `!lambda`.

| Action / condition | Parameters | Effect |
|---|---|---|
| `eqiva_access.set` | `key`, `rights` (`permanent` / `timed` / `blocked`, any case), `program` (default `none`, used for `timed` only) | Store or overwrite an entry. An invalid key, rights or program, or no free entry, stores nothing and publishes `error:<key>`. |
| `eqiva_access.remove` | `key` | Remove an entry (a key without entry: nothing happens). |
| `eqiva_access.remove_prefix` | `prefix` (not empty) | Remove every entry whose key starts with it, e.g. `finger:` after deleting all fingers. |
| `eqiva_access.request` | `key` | Publish the entry to `program`. |
| `eqiva_access.allowed` (condition) | `key`, `unknown` (`allow` / `deny`, default `deny`) | True if the entry allows opening now; publishes `event`. |

</details>

- **Keys:** 1-31 characters of `A-Z a-z 0-9 _ . : @ -`. Conventions: `finger:<id>` for fingerprints,
  `ha:<name>` for Home Assistant users. When a finger is deleted or enrolled, remove its entry (the example
  does it in "Remove finger", "Remove all" and `on_enrollment_done`), so a new finger never inherits old rights.
- **Rights:** `permanent` always opens, `blocked` never. `timed` opens only inside its week program - the
  grammar of the lock's user programs: `Mo-Fr 0700-1800; Sa,Su 0900-2100`, up to 3 periods per day in
  5-minute steps, the end is exclusive, days not listed and `none` mean no access. Times are the **local time
  of the timezone of ESPHome's `time:`**. Without a valid clock (e.g. right after boot, before the first time
  sync) `timed` is denied (`denied:<key>:notime`).
- **Flash:** the entries survive reboots. A change reaches the flash at the next preferences sync, within
  60 s (`flash_write_interval` of `preferences:`) or on a restart through ESPHome - cutting the power earlier
  loses it.
- **Home Assistant users are a policy, not authentication:** the ESP cannot check who calls a Home Assistant
  action. An action like `open_as` with a `who` variable (commented out in
  [`example_web_ui.yaml`](example_web_ui.yaml)) applies the rights of `ha:<who>`, but anyone who may call the
  action can pass any name. The web UI does not edit `ha:<name>` entries: manage them from Home Assistant through
  the example's entities "Access Key", "Access Rights" and "Access Program Text" and the buttons "Save Access" /
  "Remove Access" / "Read Access" (they run `eqiva_access.set` / `eqiva_access.remove` / `eqiva_access.request`),
  or with an own API action.
- **Home Assistant shows states up to 255 characters:** `Access Entries` with many or long keys (about 20
  entries like `finger:12=P`) and `Access Program` with a full week of periods can exceed it; Home Assistant
  then ignores the state, the web UI still gets it, and the ESP logs a warning.

## Configuration reference

### `eqiva_ble`

```yaml
eqiva_ble:
```

Logs every eqiva lock it sees with its MAC address (`Found Eqiva device (MAC: …)`), which helps to find a lock.
Needs `esp32_ble_tracker`.

### `eqiva_key_ble`

```yaml
eqiva_key_ble:
  id: key_ble
  power_mode: fast
  on_pair_success:
    - text.set: {id: mac_address, value: !lambda 'return mac;'}
    - number.set: {id: user_id, value: !lambda 'return user_id;'}
    - text.set: {id: user_key, value: !lambda 'return user_key;'}
```

Several locks: give each entry its own `id` (a list, see [`example_eco_two_locks.yaml`](example_eco_two_locks.yaml))
and pass `id:` to the actions.

<details>
<summary>Options of <code>eqiva_key_ble</code> (10)</summary>

| Option | Default | Meaning |
|---|---|---|
| `mac_address` | - | Lock MAC for a fixed configuration; usually passed at runtime with `eqiva_key_ble.connect`. |
| `user_id` | `255` (none) | User id `0`-`7` for a fixed configuration. |
| `user_key` | `""` | User key for a fixed configuration. |
| `command_timeout` | `20s` | Pending open/unlock commands expire after this time; `0s` disables the expiry. |
| `power_mode` | `fast` | `fast`: always connected. `balanced`: connected, but asks the lock for a longer connection interval while idle. `eco`: connected only on demand. |
| `balanced_interval` | `100ms` | Connection interval in `balanced` mode (10-500 ms); a command can take up to one interval longer. |
| `idle_timeout` | `10s` | `eco`: disconnect after this time without activity (at least 5 s). |
| `eco_status_interval` | `1h` | `eco`: status request interval; `0s` = off, otherwise at least 60 s. |
| `on_pair_success` | - | After a confirmed pairing. Variables: `user_id` (int), `user_key`, `mac` (strings). |
| `on_log_entry` | - | For every new log entry, oldest first, found by `eqiva_key_ble.request_log` (the first read after boot only takes the current state). Variables: `user` (int), `name`, `source`, `action`, `result`, `timestamp` (strings). |

</details>

The power mode can be switched at runtime with `id(key_ble).set_power_mode(0|1|2)` (fast/balanced/eco), see
[`example_power_mode_select.yaml`](example_power_mode_select.yaml). With a fixed `power_mode: eco` and the web UI, add the
"Power Mode" select of that example with `initial_option: "Eco"`: otherwise the settings show the disconnected lock as a warning.

**Actions** (all take an optional `id:` of the lock; values can be templated with `!lambda`):

<details>
<summary>Actions of <code>eqiva_key_ble</code> (20)</summary>

| Action | Parameters | Effect |
|---|---|---|
| `eqiva_key_ble.connect` | `mac_address`, `user_id`, `user_key` (required) | Connect to the lock with these credentials. |
| `eqiva_key_ble.disconnect` | - | Disconnect. |
| `eqiva_key_ble.pair` | `card_key` (required); `mac_address` (deprecated) | Pair with the key card (lock in pairing mode). |
| `eqiva_key_ble.status` | - | Request the lock status. |
| `eqiva_key_ble.lock` / `unlock` / `open` | - | Lock, unlock, open (pull the latch). |
| `eqiva_key_ble.settings` | `turn_left` (bool), `key_horizontal` (bool), `lock_turns` (1-4) | Write the mounting options. |
| `eqiva_key_ble.request_mount_options` | - | Read the mounting options (text sensor `mount_options`). |
| `eqiva_key_ble.request_user_list` | - | Read the user list (`user_list`). |
| `eqiva_key_ble.set_user_name` | `user_id`, `name` (at most 20 bytes UTF-8) | Rename a user. |
| `eqiva_key_ble.set_user_rights` | `user_id`, `rights` (`blocked` / `timed` / `permanent` / `admin`) | Set a user's rights. |
| `eqiva_key_ble.remove_user` | `user_id` | Remove a user from the lock. |
| `eqiva_key_ble.request_user_program` | `user_id` | Read a user's access times (`user_program`). |
| `eqiva_key_ble.set_user_program` | `user_id`, `program` | Write a user's access times, e.g. `Mo-Fr 0700-0800,1300-1900; Sa,Su 0900-2100` (days not listed: no access; up to 3 periods per day in 5-minute steps; `none` removes all). |
| `eqiva_key_ble.set_auto_relock_mode` | `mode` (`normal` / `always` / `program`) | Set the auto-relock mode. |
| `eqiva_key_ble.request_auto_relock_program` | - | Read the auto-relock program (`auto_relock_program`). |
| `eqiva_key_ble.set_auto_relock_program` | `from`, `until` (`HH:MM` in 15-minute steps) | Set the daily auto-relock window. |
| `eqiva_key_ble.request_log` | `publish` (default `true`) | Read the log: new entries update `last_log_entry` and fire `on_log_entry`; with `publish: true` also all pages to `lock_log`. |
| `eqiva_key_ble.publish_log` | - | Publish the last complete read to `lock_log` again (no Bluetooth traffic). |

</details>

The administration actions need admin rights of the ESP's own user on the lock (text sensor `user_rights` =
`ADMIN`); changes are made on the lock itself.

**Text sensors** (`text_sensor: - platform: eqiva_key_ble`, each optional):

<details>
<summary>Text sensors of <code>eqiva_key_ble</code> (14)</summary>

`mac_address`, `lock_status`, `low_battery`, `lock_ble_state`, `user_id`, `user_key`, `user_rights`,
`user_list`, `auto_relock_mode`, `auto_relock_program`, `mount_options`, `user_program`, `lock_log`,
`last_log_entry`.

</details>

### `shelly_dw`

```yaml
shelly_dw:
  - id: door_sensor
    mac_address: AA:BB:CC:DD:EE:FF   # optional, can be set at runtime
    door:
      name: Status
    battery:
      name: Shelly Battery
    rotation:                        # optional
      name: Door Angle
```

Reads a Shelly BLU Door/Window (BTHome v2, encryption off). `door` is a binary sensor (on = open), `battery` a
sensor in %, `rotation` (optional) the angle in ° from the closed position (BTHome rotation; the Shelly measures it about 2 s
after an opening, e.g. on a tilting garage door). The action `shelly_dw.set_mac_address` (`id`, `mac_address`) changes the sensor at runtime; an
empty MAC means no sensor, and the old values become unknown until the next frame. See
[`example_shelly_dw.yaml`](example_shelly_dw.yaml).

### `homekit_lock`

```yaml
homekit_lock:
  lock_id: door_lock               # the lock entity
  name: Front Door                 # name in Apple Home, default: friendly_name of the device
  low_battery: low_battery         # optional: the low_battery text sensor of eqiva_key_ble
  # doorbell: doorbell_button      # optional: a binary_sensor, rings in Apple Home when it turns on
  # door_sensor: door_status       # optional: a binary_sensor, ON = open, a contact sensor in Apple Home
  # door_sensor_battery: door_battery  # optional: its battery in %, a warning in Apple Home at 20 % or less

# Optional: settings that can be changed at runtime
# switch:
#   - platform: homekit_lock
#     enabled:
#       name: "HomeKit"              # OFF: not in Apple Home at all
#     door_sensor:
#       name: "HomeKit Door Sensor"  # shows the contact sensor in Apple Home or hides it
#     doorbell:
#       name: "HomeKit Doorbell"     # rings in Apple Home or not
#     pull_latch:
#       name: "HomeKit Pull Latch"   # "unlock" in Apple Home also pulls the latch

text_sensor:
  - platform: homekit_lock
    setup_uri:
      name: "HomeKit Setup"        # QR code in the web UI
    # setup_code:                  # the code as text, e.g. for Home Assistant
    #   name: "HomeKit Code"

button:
  - platform: template
    name: "Restart HomeKit"
    on_press:
      - homekit_lock.restart:
  - platform: template
    name: "Reset HomeKit"
    on_press:
      - homekit_lock.reset_pairings:
```

Shows one lock entity as an accessory in Apple Home. It is a small HomeKit accessory (HAP over IP) of its own: no
bridge, no additional task, and the crypto library is the one ESPHome's API encryption uses anyway. Complete
example: [`example_homekit.yaml`](example_homekit.yaml).

To add it: open the web UI -> Settings -> Apple Home and scan the QR code in the Home app (Add accessory), or choose
"More options" there and enter the code. The accessory is not certified by Apple, so iOS asks for a confirmation.
Access from outside and automations need a home hub.

**Setup code:** without `setup_code:` the device generates one itself. It is only kept in RAM, works for one pairing
and is replaced after every restart and reset ("Generate a new code" in the web UI). As long as the lock is not paired
it is in the log and in the two text sensors (afterwards they show `PAIRED`). Whoever can read them can add the lock,
so protect the web UI with `auth:`.

In an existing YAML also give the lock and the `low_battery` text sensor an `id:`, and let the lambda of the lock end
with `return {};`, see "State" below.

<details>
<summary>Options of <code>homekit_lock</code> (20)</summary>

| Option | Default | Meaning |
|---|---|---|
| `lock_id` | required | The lock entity. |
| `setup_code` | generated | Your own fixed code, `"XXX-XX-XXX"`. Trivial codes that Apple rejects are refused. The firmware then contains only a verifier, and the code itself only if one of the text sensors shows it. |
| `name` | `friendly_name` | Name in Apple Home (can be changed there). |
| `low_battery` | - | A text sensor with `true` / `false`; Apple Home warns about a low battery. |
| `doorbell` | - | A binary sensor (the button); every change from `OFF` to `ON` rings in Apple Home. See "Doorbell" below. |
| `door_sensor` | - | A binary sensor (`ON` = open), e.g. of `shelly_dw`; a contact sensor in Apple Home. See "Door sensor" below. |
| `door_sensor_battery` | - | A sensor in %, e.g. the `battery` of `shelly_dw`; the contact sensor reports a low battery at 20 % or less. Needs `door_sensor`. |
| `outlet` | - | A switch, e.g. the relay of a smart plug that the ESP is part of; an outlet in Apple Home. See "Outlet" below. |
| `outlet_name` | `Outlet` | Its name in Apple Home (can be changed there). |
| `outlet_type` | `outlet` | `outlet`, `light`, `fan` or `switch`: what Apple Home shows, each with its own symbol. |
| `outlet_power`, `outlet_energy`, `outlet_voltage`, `outlet_current` | - | Sensors in W, kWh (or Wh), V and A: what the outlet measures. Need `outlet`. |
| `open_on_unlock` | `false` | `true`: "unlock" in Apple Home pulls the latch (the lock's `open`), so the door opens. To change it at runtime use the switch `pull_latch` instead. |
| `command_timeout` | `20s` | If the lock has not reached the requested state by then, Apple Home goes back to the real state. |
| `manufacturer`, `model` | `eQ-3`, `eqiva` | Shown in the accessory details. |
| `port` | `51827` | TCP port. |
| `max_connections` | `8` | Phones, tablets and home hubs connected at the same time (HomeKit expects at least 8). |

</details>

- **State:** Apple Home always shows the state the lock reports, never the requested one: "locking..." until the lock
  is locked, "unknown" until the first report after a boot. The lock entity should therefore return `{}` and not
  `LOCK_STATE_LOCKED` while nothing is known (see the example).
- **Doorbell:** `doorbell:` is meant for a button without a camera. The press is sent as a doorbell event of the same
  accessory, so no new pairing is needed. Notifications need a home hub. The Home app only has a tile and settings for
  doorbells with video, so there is none for this one. Leave the option out if a video doorbell already rings in Apple
  Home (e.g. Scrypted with the same button), otherwise every press notifies twice.
  The first state after a restart of the ESP never rings, nor does the first one after the state was unknown (e.g.
  because of a `timeout` filter), so the binary sensor has to report `OFF` before a press (a GPIO does that by itself).
- **Door sensor:** `door_sensor:` adds a contact sensor to the same accessory, so no new pairing is needed. It is meant
  for an automation that locks after the door was closed (needs a home hub). As long as the binary sensor has no state,
  Apple Home gets "open" and a fault, never "closed". The first "closed" after a restart of the ESP therefore looks
  like a door that has just been closed, and such an automation may lock it.
  With `door_sensor_battery:` the contact sensor also reports a low battery, separately from the battery of the lock.
  A battery level that is not known counts as normal, also after a restart of the ESP until the sensor has reported
  again.
- **Outlet:** `outlet:` adds an outlet to the same accessory, so no new pairing is needed. If the switch does not follow
  a command within a second, Apple Home goes back to the real state. With `outlet_power:` the outlet is "in use" from
  1 W on, otherwise whenever it is on. HomeKit has no electrical values: **Apple Home does not show them**, other apps
  for HomeKit do (they are the characteristics of Eve's own plugs). To see the power in Apple Home use `matter_lock`.
  Changed values are sent at most every 5 seconds. `outlet_type` can also be changed at runtime with a lambda, e.g.
  `id(homekit).set_outlet_type(homekit_lock::OUTLET_FAN);`. No new pairing is needed, but Apple Home takes it for a new
  device: it forgets the room, the name and the automations of the old one.
- **Switches** (`switch: - platform: homekit_lock`, all optional, the state survives a restart; `OFF` by default except
  `enabled`):
  - `enabled`: `OFF`: HomeKit is off. The lock is not announced in the network, accepts no connection and shows no setup
    code (the text sensors are empty). The pairings stay: after `ON`, Apple Home reaches the lock again. `ON` by default.
  - `door_sensor`: the contact sensor is only part of the accessory while the switch is `ON`; without the switch it
    always is. No new pairing is needed after a change, but expect that Apple Home forgets the automations of a sensor
    that disappears.
  - `doorbell`: the same for the doorbell of `doorbell:`. Switching it on does not ring. A doorbell that already rings
    in Apple Home disappears when this switch is added, until it is turned on; `restore_mode: RESTORE_DEFAULT_ON`
    avoids that.
  - `pull_latch`: `ON`: "unlock" in Apple Home also pulls the latch, so the door opens. A lock without `open` is only
    unlocked. Cannot be combined with `open_on_unlock: true`.
- **`homekit_lock.restart`** (action, optional `id:`) closes all connections, announces the lock in the network again
  and generates a new setup code if it is not paired (a fixed `setup_code:` stays the same). Existing pairings stay.
- **`homekit_lock.reset_pairings`** (action, optional `id:`) forgets all pairings, e.g. after the accessory was
  removed in Apple Home while the ESP was offline.

**Limitations of `homekit_lock`:**

- One lock and one accessory per ESP. ESP32 only.
- At most 16 pairings.
- Events are not stored: if no Apple device is connected when somebody rings, that ring is lost.
- The doorbell only knows a single press.
- An opened lock is shown as "unlocked". Apple Home has no command of its own for pulling the latch, only the settings
  above.
- Batteries are only normal or low, without a percentage.
- No automatic locking in the settings of the lock, no lock log, no users and no access codes in Apple Home.

### `matter_lock`

```yaml
external_components:
  - source: github://digaus/esphome-components-eqiva

network:
  enable_ipv6: true

matter_lock:
  id: matter_door_lock
  lock_id: door_lock               # the lock entity
  product_name: Front Door         # shown while pairing, default: the name of the device
  # vendor_name: eqiva             # optional: the manufacturer, default: ESPHome
  low_battery_id: low_battery      # optional: the low_battery text sensor of eqiva_key_ble
  # door_sensor_id: door_status    # optional: a binary_sensor, ON = open
  # contact_sensor: true           # optional: the door also as a contact sensor
  # contact_battery_id: door_battery  # optional: its battery in %
  # doorbell_id: doorbell_button   # optional: a binary_sensor, ON = pressed
  # Automatic locking waits until this is true; lock_status_fresh: see example_matter.yaml
  auto_relock_condition: |-
    return id(lock_ble_state).state == "ESTABLISHED" && id(lock_status_fresh) &&
           (id(lock_state).state == "UNLOCKED" || id(lock_state).state == "OPENED");

# Optional: settings that can be changed at runtime
# switch:
#   - platform: matter_lock
#     door_sensor:
#       name: "Matter Door Sensor"  # shows the contact sensor or hides it
#     doorbell:
#       name: "Matter Doorbell"     # shows the doorbell button or hides it
#     pull_latch:
#       name: "Matter Pull Latch"   # "unlock" also pulls the latch
#     battery_percent:
#       name: "Matter Battery Percent"  # battery of the lock as 100 % or 10 %, meant for Alexa

text_sensor:
  - platform: matter_lock
    qr_code:
      name: "Matter Setup"         # QR code in the web UI
    pairing_code:
      name: "Matter Pairing Code"

binary_sensor:
  - platform: matter_lock
    commissioning_window:
      name: "Matter Commissioning Window"  # ON: an app can add the lock

button:
  - platform: template
    name: "Open Matter Commissioning"
    on_press:
      - matter_lock.open_commissioning_window:
  - platform: template
    name: "Matter Factory Reset"
    on_press:
      - matter_lock.factory_reset:

lock:
  - platform: template
    id: door_lock
    # ...
    unlock_action:
      - lambda: 'id(matter_door_lock).unlock_requested();'   # see "Automatic locking"
      - eqiva_key_ble.unlock:
    open_action:
      - lambda: 'id(matter_door_lock).unlock_requested();'
      - eqiva_key_ble.open:
```

Shows one lock entity as a Matter door lock. It uses the official Matter SDK of Espressif
([`espressif/esp_matter`](https://components.espressif.com/components/espressif/esp_matter), downloaded by the first
compile) over Wi-Fi or Ethernet, and needs ESPHome 2026.10 or newer. Complete example:
[`example_matter.yaml`](example_matter.yaml). Can be combined with `homekit_lock`; Apple Home then shows the lock twice
if both are added.

To add it: open the web UI -> Settings -> Matter and scan the QR code in the app, or enter the pairing code. The lock
can be added during the first 48 hours after a start as long as it is in no app. "Allow pairing" in the web UI (the
action `matter_lock.open_commissioning_window`) makes that possible again; once the lock is in an app only for 15 minutes,
e.g. for a second app.

> [!IMPORTANT]
> The Matter codes always stay the same. Whoever has read them once can add the lock while pairing is allowed, so
> protect the web UI with `auth:`.

<details>
<summary>Options of <code>matter_lock</code> (16)</summary>

| Option | Default | Meaning |
|---|---|---|
| `lock_id` | required | The lock entity. |
| `product_name` | name of the device | Shown while pairing, at most 32 bytes. |
| `vendor_name` | `ESPHome` | The name of the manufacturer, at most 32 bytes. |
| `connectivity` | - | `wifi` or `ethernet`; only needed if the configuration has both. |
| `low_battery_id` | - | A text sensor with `true` / `false`. As a percentage: the switch `battery_percent` below. |
| `door_sensor_id` | - | A binary sensor (`ON` = open), e.g. of `shelly_dw`: the state of the door as a part of the lock. |
| `contact_sensor` | `false` | `true`: shows the same door also as a contact sensor. Needs `door_sensor_id`. |
| `contact_battery_id` | - | A sensor in %, e.g. the `battery` of `shelly_dw`; low at 20 % or less. Needs `contact_sensor`. |
| `doorbell_id` | - | A binary sensor (the button); every change from `OFF` to `ON` is a press. See "Doorbell" below. |
| `outlet_id` | - | A switch, e.g. the relay of a smart plug that the ESP is part of. See "Outlet" below. |
| `outlet_type` | `outlet` | `outlet` or `light`: what the apps show. At runtime with `id(lock).set_outlet_light(true);` and a restart. |
| `outlet_power_id`, `outlet_energy_id`, `outlet_voltage_id`, `outlet_current_id` | - | Sensors in W, kWh (or Wh), V and A: what the outlet measures. Need `outlet_id`, voltage and current also `outlet_power_id`. |
| `auto_relock_condition` | - | Lambda; the automatic locking waits while it returns `false`. See "Automatic locking" below. |

</details>

<details>
<summary>Update from the version with <code>matter:</code> (esphome-matter)</summary>

- Remove the source `DavidvtWout/esphome-matter`, the whole `matter:` block and `CONFIG_DEVICE_TYPE` /
  `CONFIG_ENABLE_COMMISSIONABLE_DEVICE_TYPE` in `sdkconfig_options`.
- In `matter_lock:` remove `endpoint` and `doorbell_endpoint`, and replace `contact_endpoint` by `contact_sensor: true`.
- `product_name`, `vendor_name` and `connectivity` (`wifi` or `ethernet`) move from `matter:` to `matter_lock:`.
- If `matter:` had a `vendor_id`, `product_id` or `hardware_version`, set them in the `sdkconfig_options`, in quotes and
  the ids in hex (a decimal number is read as hex, too). Otherwise the device reports the defaults, and with other ids
  the QR code changes:

  ```yaml
  esp32:
    framework:
      type: esp-idf
      sdkconfig_options:
        CONFIG_DEVICE_VENDOR_ID: "0xFFF1"              # vendor_id, default 0xFFF1
        CONFIG_DEVICE_PRODUCT_ID: "0x8000"             # product_id, default 0x8000
        CONFIG_DEFAULT_DEVICE_HARDWARE_VERSION: "0"    # hardware_version, default 0
  ```

- `platform: matter` becomes `platform: matter_lock`, and the actions `matter.factory_reset` and
  `matter.open_commissioning_window` become `matter_lock.factory_reset` and `matter_lock.open_commissioning_window`.
- The pairing codes and the pairings are stored as before. They should stay if the endpoints were numbered as in the old
  example: lock 1, contact sensor 2, doorbell 3.
- No longer possible: a `pairing_code:` of your own, `hardware_version_string`, other endpoints and clusters with their
  actions and triggers (`matter.set_attribute`, `matter.send_command`, `matter.send_event`, `on_attribute`),
  `matter.close_commissioning_window`, the text sensors of the apps (`fabric_1`, ...), Thread, and pairing over Bluetooth.

</details>

- **State:** the app shows the state the lock reports, and "unknown" until the first report after a boot. As for
  `homekit_lock` the lock entity should return `{}` while nothing is known. While the lock is not connected, the app
  keeps showing its last state, even if somebody turns the lock by hand.
- **Automatic locking:** off until an app sets a time, e.g. "Lock After Closing" in Apple Home. The time survives a
  restart. The ESP then locks by itself, also without a connection to the app. The time runs while the lock is unlocked
  and the door is closed, starts again whenever the door closes, and is at least 5 seconds, also if the app says
  "immediately". With `door_sensor_id` it does not lock while the last report of the sensor is "open" or its state is
  unknown, which it also is after a restart of the ESP until the sensor has reported. After 3 failed attempts it gives up
  until the door is opened or the lock is unlocked again. A command the lock does not react to at all is not repeated
  before the door or the lock has changed.
  - `auto_relock_condition` should be `false` while the lock is not connected, as above. Otherwise the lock command stays
    pending and is sent after the next connect, even if the door is open by then.
  - It therefore needs the power mode `fast` (default) or `balanced`. With `eco` the lock is mostly not connected, so it
    is only locked after the next connect, which can take an hour or longer.
  - **Do not rely on the automatic locking with `power_mode: eco` and a `shelly_dw`:** the door then mostly stays
    unlocked, because every connect also pauses the scan, see below. This is new: the first version of `matter_lock`
    locked it after the next connect, but also if the door had been opened while the ESP was connecting.
  - Call `unlock_requested()` before every unlock or open that does not come from Matter, as above. The time then starts
    again, so that the automatic locking cannot replace that command.
  - Keep the scan for a Bluetooth door sensor running (`continuous: true`, no `esp32_ble_tracker.stop_scan`), otherwise
    the ESP does not notice that the door was opened. Every Bluetooth connection that the ESP opens still pauses it, not
    only the one to this lock, but also one to a second lock or of a `ble_client`. So does a firmware update.
  - If `door_sensor_id` is the `door` of a `shelly_dw`, such a pause stops the automatic locking, also a time that is
    already running. It starts again with the next report of the Shelly: when the door moves, otherwise about every 30
    minutes. The same applies if the ESP was blocked for more than a second. So with a device that is connected every
    minute, a time of 3 minutes never ends and the door stays unlocked.
  - With another Bluetooth sensor a door that was opened during the pause can be locked.
  - A lock that reports an unknown position (`LOCK_STATE_JAMMED` in the example) is not locked automatically until it
    reports "unlocked" again.
  - Removing the lock from the app does not switch it off. Switch it off in the app first, or use "Matter Factory Reset".

> [!WARNING]
> Without `door_sensor_id` the automatic locking does not know the door and also locks while it is open. With it the ESP
> only knows the last report of the sensor: if a report is lost, the sensor is out of range or its battery is empty, it
> can lock an open door, too.

- **Contact sensor:** `contact_sensor` shows the door a second time as a sensor of its own, e.g. for automations of
  the app. Switching it on or off with `door_sensor` needs no new pairing.
- **Doorbell:** the button appears as a programmable button for automations. Apple Home shows it as not configured until
  an action is assigned to the press. A press runs that action, but does not ring a chime. The first state after a
  restart of the ESP is never a press, nor is the first one after the state was unknown.
- **Outlet:** an On/Off Plug-in Unit, and for the measured values an Electrical Sensor that refers to it. Apple Home shows
  the power from iOS 27 on. The switch keeps its own `restore_mode`: a state for the start that an app stores in Matter
  (`StartUpOnOff`) has no effect. Power, voltage and current are sent at most every 5 seconds, the energy every minute.
  The energy should go on counting after a restart of the ESP; if its sensor starts at 0 again, so does Matter.
- **Switches** (`switch: - platform: matter_lock`, all optional and `OFF` by default, the state survives a restart):
  - `door_sensor`, `doorbell`: the contact sensor or the button is only part of the device while the switch is `ON`;
    without the switch it always is.
  - `pull_latch`: `ON`: "unlock" in the app also pulls the latch, so the door opens. A lock without `open` is only
    unlocked.
  - `battery_percent`: `ON`: the battery of the lock is also reported as a percentage. Meant for Alexa, which shows 0 %
    without a percentage. It is an estimate: 100 % while the battery is OK, 10 % when it is low. Needs `low_battery_id`.
- **`matter_lock.factory_reset`** (action) makes the ESP forget all apps, switches the automatic locking
  off and restarts the ESP. The lock itself stays paired. In the apps the lock stays as not reachable until it is removed
  there.

**Tested** with an ESP32-S3 (LilyGO T-ETH-Lite, 16 MB flash, Ethernet with W5500), a real lock and Apple Home:

- Lock, unlock with and without `pull_latch`, automatic locking after closing the door, a lock that was turned by hand,
  the door state, the contact sensor and both batteries.
- The update from the previous version on top of esphome-matter: the pairings, the pairing code and the settings were
  still there.
- The doorbell with a press simulated by the ESP: it runs the action assigned in Apple Home.

With Alexa, these were tested: pairing, lock, unlock with and without `pull_latch`, the battery of the door sensor, the
battery of the lock with `battery_percent`, and the doorbell, where a simulated press started a routine. Alexa blocks
unlocking by default, it has to be allowed in the Alexa app.

Matter over Wi-Fi and the outlet were only compiled, not run. Google Home was never tested.

**Limitations of `matter_lock`:**

- Needs a lot of memory: [`example_matter.yaml`](example_matter.yaml) uses 1.77 MB of flash and 55 % of the static RAM
  of an ESP32-S3. Without changes it does not fit an ESP32-C3 with 4 MB flash and OTA (1.93 MB, the app partition has
  1.8 MB), see below. It does not link for the classic ESP32 (too little static RAM). Other chips were not tried.
- One lock per ESP, and no other Matter devices on the same ESP. No Thread, and no pairing over Bluetooth.
- Not certified: the device uses the test vendor id `0xFFF1`. Google Home and Home Assistant only accept it after
  [additional steps](https://github.com/DavidvtWout/esphome-matter#ecosystem-specific-settings).
- At most 5 apps at the same time (`CONFIG_MAX_FABRICS` in the `sdkconfig_options`).
- No "locking..." and "unlocking...": the app shows the last state until the lock has reported the new one.
- No PIN codes, no users and no lock log.
- An opened lock is shown as "unlocked". There is no command of its own for pulling the latch, only the switch
  `pull_latch`.
- The contact sensor has no "unknown": a door whose state is not known counts as open. The first "closed" after a
  restart of the ESP therefore looks like a door that has just been closed.
- The battery of the lock is only OK or low, so Alexa shows 0 % unless the switch `battery_percent` is `ON`. Its
  percentage is an estimate, not measured. After switching it `OFF`, Alexa keeps showing the last percentage.
- After a restart of the ESP, the lock and the door sensor have no percentage until their first report, so Alexa may show
  0 % for a while.
- A new percentage is sent at most every 10 seconds. Switching `battery_percent` and a change from or to "unknown"
  are sent at once.
- The doorbell is a button (Generic Switch) with a single press, not a Matter doorbell; as far as known, Apple Home does
  not support those. Matter stores the last presses, so an app that was not connected may get an old one later. Alexa
  shows the one button as two remotes (cause unknown). A press triggers both, so one routine on one of them is enough.

<details>
<summary>ESP32-C3 with 4 MB flash (not tested)</summary>

An ESP32-S3 with 8 MB flash is recommended. With the options below `example_matter.yaml` also fits an ESP32-C3 with 4 MB
flash and OTA. This was **only compiled, never run**: it could work, but nobody has checked yet whether the RAM is enough
while Wi-Fi, Bluetooth and Matter are running.

```yaml
esp32:
  variant: ESP32C3
  board: esp32-c3-devkitm-1
  flash_size: 4MB
  framework:
    type: esp-idf
    sdkconfig_options:
      CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT: y  # a failed assert no longer says where
      CONFIG_ESP_ERR_TO_NAME_LOOKUP: n                   # errors as numbers instead of names
      CONFIG_MBEDTLS_ERROR_STRINGS: n                    # the same for TLS
      CONFIG_BT_BLE_42_DTM_TEST_EN: n                    # no radio test mode
      CONFIG_BT_GATTS_ENABLE: n                          # the ESP cannot be a Bluetooth server, e.g. for esp32_improv

logger:
  hardware_uart: USB_SERIAL_JTAG
  level: WARN                                            # no info and debug messages in the log
```

| Compiled with these options | Size | App partition (1.84 MB) |
|---|---|---|
| `example_matter.yaml` | 1.78 MB | 55 KB free |
| The same with a fingerprint sensor, without access entries | 1.82 MB | 14 KB free |
| With users, access entries, night lock, door sensor, fingerprint sensor and fallback hotspot, minified UI | 1.94 MB | **99 KB too big** |

[`web_ui/eqiva-ui.min.js`](web_ui/eqiva-ui.min.js) instead of `eqiva-ui.js` saves about 17 KB more. Later versions of
ESPHome or the Matter SDK can need more, so an update may no longer fit.

</details>

## Examples

| File | Shows |
|---|---|
| [`example.yaml`](example.yaml) | Lock control and pairing with text inputs (power mode `fast`). |
| [`example_web_ui.yaml`](example_web_ui.yaml) | Everything with the web UI: administration, log, door sensor and night lock, firmware updates, optional fingerprint sensor with access entries. |
| [`example_admin.yaml`](example_admin.yaml) | Lock administration from Home Assistant: users, rights, auto-relock, access times, log. |
| [`example_balanced.yaml`](example_balanced.yaml) | Power mode `balanced`. |
| [`example_eco.yaml`](example_eco.yaml) | Power mode `eco`. |
| [`example_eco_two_locks.yaml`](example_eco_two_locks.yaml) | Two locks in `eco` mode on one ESP32. |
| [`example_power_mode_select.yaml`](example_power_mode_select.yaml) | Power mode switchable at runtime. |
| [`example_homekit.yaml`](example_homekit.yaml) | The lock in Apple Home, without Home Assistant. |
| [`example_matter.yaml`](example_matter.yaml) | The lock as a Matter door lock with automatic locking, without Home Assistant; ESP32-S3 with 8 MB flash. |
| [`example_shelly_dw.yaml`](example_shelly_dw.yaml) | Shelly BLU Door/Window with a MAC changeable at runtime. |

The examples read credentials from `secrets.yaml` (`wifi_ssid`, `wifi_password`, `ap_password`,
`api_encryption_key`, `ota_password`; the examples with the web UI - [`example_web_ui.yaml`](example_web_ui.yaml),
[`example_homekit.yaml`](example_homekit.yaml) and [`example_matter.yaml`](example_matter.yaml) - need no
`ota_password`, their native OTA uses the API encryption key, but `web_username` and `web_password` for the web page
login).

## Development

- [`web_ui/demo/`](web_ui/demo) runs the UI against [`demo-mock.js`](web_ui/demo/demo-mock.js), a simulated ESP in
  the browser with demo states, so the UI can be developed without hardware. It is also the live demo; it is never
  part of the firmware and sends no request (it answers the UI's requests itself). Start
  `python3 -I web_ui/dev/serve.py 8080` ([`serve.py`](web_ui/dev/serve.py) serves only `web_ui/` and only to
  `127.0.0.1` / `localhost`) and open `http://127.0.0.1:8080/web_ui/demo/`; `http://127.0.0.1:8080/web_ui/`
  redirects to the demo like the root of the live demo. Query parameters: `set=` (entity sets `finger`, `fw`,
  `homekit`, `matter`, `demo`, `live`, `noshelly`, `nomac`, `minimal`, joined by `+`; default `finger+fw+homekit+demo`), `mode=` (test modes,
  listed in the header of `demo-mock.js`), `stream=` (seconds until a simulated reconnect).
- [`web_ui/dev/screenshots.sh`](web_ui/dev/screenshots.sh) renders the two screenshots at the top with headless Chrome
  (`bash web_ui/dev/screenshots.sh`, macOS). [`web_ui/dev/smoke.sh`](web_ui/dev/smoke.sh) checks that every demo
  state renders (`bash web_ui/dev/smoke.sh`); it also runs in CI
  ([`Web UI demo`](.github/workflows/pages.yml)) on every PR touching `web_ui/`.
- [`web_ui/dev/minify.sh`](web_ui/dev/minify.sh) writes `eqiva-ui.min.js` (`bash web_ui/dev/minify.sh`, needs Node.js).
  Run it after every change of `eqiva-ui.js`; `--check` only tells whether the file is up to date.
- [`tests/matter_lock/`](tests/matter_lock) tests the logic of `matter_lock` that needs neither ESPHome nor Matter,
  on the computer (C++17 compiler, no hardware). From the root of the repository:
  ```bash
  for t in auto_relock battery doorbell outlet pending; do
    clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/${t}_test.cpp -o /tmp/${t}_test &&
      /tmp/${t}_test
  done
  ```
- [`tests/shelly_dw/`](tests/shelly_dw) tests in the same way when a report of the door counts as outdated; the command
  is in the header of [`door_report_test.cpp`](tests/shelly_dw/door_report_test.cpp).
- [`tests/eqiva_key_ble/`](tests/eqiva_key_ble) tests the bytes of the messages to the lock in the same way; the command
  is in the header of [`message_test.cpp`](tests/eqiva_key_ble/message_test.cpp).

## Troubleshooting

- **Pairing fails:** put the lock into pairing mode again (open button, 5 s) and retry; "Connect" continues
  with the stored lock.
- **No connection with two locks or other BLE clients:** each lock needs one BLE connection slot of the ESP.
- **Administration does nothing:** the ESP's own user needs admin rights on the lock ("ESP Rights" = ADMIN).
- **A part is missing in the web UI:** its entities are missing or renamed (see "Entity names").

## Credits

Big thanks to previous work done by:  [@MariusSchiffer](https://github.com/MariusSchiffer/esp32-keyble), [@tc-maxx](https://github.com/tc-maxx/esp32-keyble), [@lumokitho](https://github.com/lumokitho/esp32-keyble) and the original creator [@oyooyo](https://github.com/oyooyo/keyble)

## License

See [LICENSE](LICENSE). Exception: `matter_node.*`, `sdk.py`, `text_sensor.py`, `binary_sensor.py` and `sdk_platform/` in
`components/matter_lock` are based on [esphome-matter](https://github.com/DavidvtWout/esphome-matter) and its fork of the
Matter SDK, and are under the Apache License 2.0, see
[LICENSE-APACHE-2.0](components/matter_lock/LICENSE-APACHE-2.0).
