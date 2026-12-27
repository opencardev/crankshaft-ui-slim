# OBD in the Slim UI

Status: implemented on `feature/obd-ui-spec` (settings rail and OBD screen). Per `agent.md`, the mockups in section 5 came before the build. Core gaps 1 to 4 in section 3 are still open, and the manual checks in section 9 are not done.

## 1. Purpose and Scope

- Show OBD adapter status and live readings, and let the user read stored and pending trouble codes.
- Phase 1 is a new OBD screen on the settings rail. It shows adapter status, speed and battery voltage, and trouble-code reads.

Out of scope for phase 1:

- Clearing trouble codes (mode 04). Refused by core until a write capability exists.
- State of charge. Waits for `obd/soc`, which core does not publish yet.
- A driving overlay on the projection view. It would touch the projection and video pipeline, so it is phase 2.
- Trouble-code descriptions. No code table exists in the repo yet.
- Adapter setup (choosing a profile, device or pairing). That stays in config for now.

## 2. Ownership and Boundaries

- Core owns all OBD logic: transports, profiles, reconnect, stale detection and DTC decoding. See `docs/comprehensive/OBD.md` in the core repo.
- The UI adapter (C++) subscribes to `obd/*`, turns core's messages into properties, sends `obd/dtc/request`, and maps reason codes to text.
- QML only presents those properties. Control logic does not go in QML (see `agent.md`).

## 3. Core Topics the UI Uses

| Topic | Direction | Payload | Used for |
| --- | --- | --- | --- |
| `obd/state` | core to UI | `{state, adapter, transport, reason, lastGoodMs}` | Adapter status line and error text |
| `obd/pid` | core to UI | `{pid, name, value, unit, timestampMs}` | Speed (`0x0D`, km/h) and battery voltage (`0x42`, V) |
| `obd/dtc/request` | UI to core | `{kind: "stored" \| "pending"}` | Read buttons |
| `obd/dtc/result` | core to UI | `{kind, codes, count, reason, timestampMs}` | Trouble-code list and error text |

States core publishes today: `stopped`, `connecting`, `connected`, `reconnecting`, `stale` and `error`. Core publishes `stale` itself, with reason `no_fresh_reading`, so the UI uses that state rather than computing its own age rule.

Core gaps the UI depends on. The UI cannot be fully correct without these, and they are core changes:

1. **No replay on subscribe.** `obd/state` and `obd/pid` are sent only when they change. `WebSocketServer::handleSubscribe` replays `audio/state` but nothing for OBD, so a UI that opens later shows nothing until the next change. The fix follows the `audio/state` pattern: replay the last `obd/state` and the last reading per PID on subscribe.
2. **No "disabled" signal.** When `core.obd.enabled` is off, `startObdServiceFromConfig` returns without publishing. The UI can't tell "not configured" from "not started yet". Proposed fix: publish `obd/state` with `state: "disabled"` at startup when OBD is off. This is additive, and old clients ignore unknown states.
3. **BLE open reasons are lost.** `BleTransport::open` logs its reason (`not_paired`, `device_not_found`, `connect_failed`, and so on), but `ObdService` publishes only `transport_open_failed`. So the pairing text in section 4 cannot show until core carries the transport reason into `obd/state`. Proposed fix: put the transport reason in the `reason` field, for example `transport_open_failed: not_paired`, or add a separate field.
4. **Reconnect attempts are not published.** `reconnecting` carries the reason that started the reconnect, not the attempt number. Showing "attempt N of M" needs an `attempt` and `maxAttempts` field, which is optional.

## 4. UI States

The UI derives one display state from `obd/state`.

| Display state | Source | Text shown |
| --- | --- | --- |
| Not enabled | `state: disabled` (gap 2) | "OBD is off. Enable it in the core configuration." |
| Not running | `state: stopped` | "OBD is not running." |
| Waiting | no state received yet | "Waiting for OBD status..." (until gap 2 is fixed, this also shows when OBD is off) |
| Connecting | `state: connecting` | "Connecting to the adapter..." |
| Connected | `state: connected` | "Connected" |
| Reconnecting | `state: reconnecting` | "Reconnecting..." (with "attempt N of M" after gap 4) |
| Stale | `state: stale` | Readings greyed out with "Values may be out of date" |
| Error | `state: error` | The reason text from the table below |

Reason codes core publishes today, mapped to text in C++:

| Reason code | Where it comes from | Text |
| --- | --- | --- |
| `transport_open_failed` | Service start or reconnect | "Could not open the adapter connection." |
| `adapter_init_failed` | Adapter setup | "The adapter did not accept setup." |
| `reconnect_exhausted` | After the last reconnect attempt | "Could not reconnect to the adapter." |
| `no_fresh_reading` | Stale state | "No recent readings from the adapter." |
| `no_reply` | Reads and reconnects | "The adapter is not answering." |
| `obd_disabled` | DTC result | "OBD is off." |
| `obd_not_running` | DTC result | "OBD is not running. Try again after it starts." |
| `invalid_kind` | DTC result | "Internal error: unknown code type." |
| anything else | Any | "OBD error: <code>" |

The UI maps these BLE reasons to text now, but they only show after gap 3 is fixed. Core sends `transport_open_failed` for these failures today, so that text is what shows until then:

| Reason code | Text |
| --- | --- |
| `not_paired` | "Pair the adapter first. Hold its button to open pairing, then pair." |
| `device_not_found` | "The adapter was not found. Check its address in the settings." |
| `connect_failed`, `services_not_resolved`, `gatt_not_found`, `notify_failed` | "Could not talk to the adapter. Pair it again if this continues." |

Readings show "--" when there is no value. Speed shows whole numbers and voltage one decimal place.

Trouble-code reads:
- A read button is disabled while a read of that kind is pending.
- The UI gives up on a pending read after 15 s with "No reply from the adapter". The UI sets the timeout, because core does not send one.
- An empty `codes` list with no reason shows "No stored codes" or "No pending codes".
- A `reason` on the result shows the reason text from the table above.

## 5. Mockups

These are text mockups. The HTML mockup is still to do if you want one.

Landscape (settings panel 760 by 460, the existing layout for rotations 0 and 180):

```
+--------------------------------------------------------------+
| Settings                                       Slim UI       |
+--------------------------------------------------------------+
|  Display     | Adapter                                       |
|  Audio       | OpenDIAG, BLE: connected                      |
|  Connection  |                                               |
|  Bluetooth   | Readings                                      |
|  [OBD]       | Speed        52 km/h                          |
|              | Battery      14.1 V                           |
|              |                                               |
|              | Trouble codes                                 |
|              | [ Read stored ]   [ Read pending ]            |
|              | Stored: P0133, P0420                          |
|              | Read-only. Clearing codes is not available.   |
+--------------------------------------------------------------+
```

Stale (core reports `stale`, so the values are greyed out):

```
|  Adapter                                                     |
|  OpenDIAG  ·  BLE            ◌ Stale                         |
|  Values may be out of date                                   |
|  Speed            --  (last 52 km/h)                         |
```

Error (adapter not reachable):

```
|  Adapter                                                     |
|  OpenDIAG  ·  BLE            ✕ Error                         |
|  Could not open the adapter connection.                      |
|  [ Read stored ]   [ Read pending ]     (disabled)           |
```

Quarter turn: the panel lays its content out at 760 by 460 and rotates it, so the rail and the OBD screen keep the landscape layout. Check the rail's text at rotations 90 and 270.

## 6. Driving State and Safety

- Reads are read-only, so the UI allows them while the vehicle is moving. Core refuses writes while driving (`driving_state_blocked`), and this spec adds no write path.
- Clearing codes is not in the UI in phase 1. Its button needs a write capability in core, the driving-state check, and a separate spec.
- The OBD tab sits inside settings, so the projection stops rendering while it is open, as it does for every settings tab. Live values update while the tab is open.
- The UI does not show a DTC description it has not got from core, so no text is guessed.

## 7. Work Breakdown

Core (blocks the UI for status):
1. Replay the last `obd/state` and `obd/pid` values on subscribe.
2. Publish `obd/state` `disabled` when OBD is off.
3. Carry the transport reason into `obd/state`, so the BLE pairing text can show.
4. Optional: add `attempt` and `maxAttempts` to `reconnecting`.

UI (`crankshaft-ui-slim`). All five are done except the manual rotation check in item 5:
1. Done: `ObdAdapter` (`src/ObdAdapter.{h,cpp}`), modelled on `BluetoothAdapter`. It subscribes through `CoreClient`, maps the status and reason codes to text, and exposes properties.
2. Done: `obd/` routing in `CoreClient` (`obdEventReceived`, next to the `bluetooth/` branch), and an `obd/#` subscription.
3. Done: `ObdAdapter` is exposed to QML as `_obdService` in `SlimUiApplicationRunner.cpp`, as `BluetoothAdapter` is exposed as `_bluetoothService`.
4. Done: `settings/ObdSettingsTab.qml`, built from `SettingsCard`, and a fifth button on the rail in `SettingsPanel.qml`.
5. Partly done: `test_obd_adapter` (14 cases) covers the reason-code mapping, the status text, the readings and the trouble-code flow. The manual check at rotations 0, 90, 180 and 270 is not done.

Phase 2 (not specified here): a driving strip with speed and voltage while settings are closed. It needs a design for the projection view first.

## 8. Decisions

1. **Placement.** A settings-panel entry in phase 1, so the projection is not touched. A driving strip is phase 2. Carried over from the draft; not separately confirmed.
2. **Reads while driving.** Decided: allowed.
3. **Pending-read timeout.** Decided: 15 s.
4. **Code descriptions.** Decided: codes only in phase 1. A descriptions table would need a source and a licence check.
5. **Label and navigation.** Decided: the label is "OBD". Decided: the settings panel uses a left rail of screens, like the desktop UI in OpenCarDev-Diag (`desktop/ui/style.css`, `.rail`, and `desktop/ui/index.html`, `nav.rail`), in place of the tab bar. The rail is a separate change that comes before the OBD screen, and it covers the four existing screens too.

## 9. Testing

- C++ unit tests for the reason-code mapping and the display-state derivation: `test_obd_adapter`, 14 cases, passing in the WSL UI build. Also run: the 9 ctest suites, all passing, and qmllint on the new QML with 0 errors.
- Manual check of the tab at rotations 0, 90, 180 and 270, and at the 760 by 460 and 460 by 760 sizes. Not done.
- Against a real adapter: the tab matches the core log for connect, reconnect and error. This is only possible after the hardware checks in the core OBD doc.
