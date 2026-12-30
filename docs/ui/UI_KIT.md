# MSix UI kit

A small set of styles, components, icons and keyboard and controller navigation for in-game
UI resources. The example resources in `examples/ui/resources` (bank, inventory, characters,
dealership, property, HUD, notifications) are built with it. Community resources can use it
as it is, re-theme it, or ignore it: nothing in msix_ui or the game requires it.

Source: `src/ui/sdk/kit/` (`kit.css`, `kit.js`, `icons.js`). It ships in the SDK package
(`@msix/ui-sdk`, folder `kit/`).

## Using it in a resource

Every resource is its own origin (`https://<id>.invalid/`) and cannot load another
resource's files, so copy the `kit/` folder into your resource and link it:

```html
<link rel="stylesheet" href="kit/kit.css">
<link rel="stylesheet" href="my-resource.css">
<script src="/_msix/msix-ui.js"></script>
<script src="kit/kit.js"></script>
<script src="kit/icons.js"></script>
<script src="app.js" defer></script>
```

The kit needs no permissions, no network and no inline scripts. It uses system fonts only:
Bahnschrift (Windows 10 and later) for titles, numbers and labels, Segoe UI for text, with
generic fallbacks elsewhere.

In this repository, `node examples/ui/tools/sync-kit.mjs` copies the kit, and the demo
helpers in `examples/ui/shared/common.js`, into every example resource. The CTest
`ui.examples.kit_in_sync` fails if a copy is stale.

## Look

The look is compact and square:
- square corners;
- a solid accent edge on the left of panels;
- condensed uppercase titles, labels and buttons;
- 28 px controls and 22 px small controls;
- thin custom scrollbars;
- dark, slightly translucent surfaces.

It is inspired by modern roleplay-server interfaces, but every shape, icon and name is original.

### Re-theming

Every component reads `--mx-*` custom properties. Override them after `kit.css`:

```css
:root {
  --mx-accent: #1fcf8f;          /* brand colour: edges, primary buttons, selection */
  --mx-accent-ink: #04140d;      /* text on the accent */
  --mx-accent-soft: rgba(31, 207, 143, 0.13);
  --mx-accent-line: rgba(31, 207, 143, 0.55);
  --mx-radius: 4px;              /* 0 = square (default) */
}
```

The bank example does exactly this to get a green brand. Other tokens:

| Group | Tokens |
|---|---|
| Surfaces | `--mx-surface` (panel), `--mx-surface-2`, `--mx-surface-3`, `--mx-hover`, `--mx-sunken` (inputs), `--mx-line`, `--mx-line-strong`, `--mx-scrim` |
| Text | `--mx-text`, `--mx-text-2`, `--mx-text-3` |
| Status | `--mx-good`, `--mx-bad`, `--mx-warn`, `--mx-info`, each with a `-soft` background |
| Shape | `--mx-radius`, `--mx-radius-lg`, `--mx-h`, `--mx-h-sm`, `--mx-gap`, `--mx-pad`, `--mx-shadow` |
| Type | `--mx-font`, `--mx-font-display`, `--mx-stretch`, `--mx-fs`, `--mx-fs-sm`, `--mx-fs-xs` |

## Components (CSS)

| Class | Use |
|---|---|
| `mx-window`, `mx-header`, `mx-brand`, `mx-title`, `mx-subtitle`, `mx-header-end`, `mx-close`, `mx-body`, `mx-footer`, `mx-status`, `mx-hints` | Panel frame: header with an icon and title, body, footer with a status line and key hints |
| `mx-btn` (+ `primary`, `ghost`, `danger`, `good`, `sm`, `lg`, `block`, `square`) | Buttons |
| `mx-input`, `mx-select`, `mx-affix` + `mx-affix-pre`, `mx-range`, `mx-stepper`, `mx-field`, `mx-label` | Form controls (number spinners hidden, custom select arrow, square slider thumb) |
| `mx-seg` | Segmented control (one of a few): buttons with `aria-pressed` or `aria-selected` |
| `mx-tabs` | Underlined tabs: buttons with `aria-selected` |
| `mx-rail` | Vertical navigation (categories, editor sections), with an optional `mx-count` |
| `mx-list`, `mx-row`, `mx-row-icon`, `mx-row-main`, `mx-row-title`, `mx-row-sub`, `mx-row-end` | Selectable rows (use `<button>` so keyboards and pads reach them) |
| `mx-card`, `mx-stats` + `mx-stat` + `mx-stat-value`, `mx-chip` (+ tones), `mx-meter`, `mx-empty` | Content blocks |
| `mx-slot`, `mx-slot-qty`, `mx-slot-meta`, `mx-slot-name` | Square inventory slots |
| `mx-toast`, `mx-scrim`, `mx-dialog` (+ parts) | Notifications and modal dialogs |
| `mx-overline`, `mx-h2`, `mx-h3`, `mx-money`, `mx-num`, `mx-muted`, `mx-faint`, `mx-hstack`, `mx-vstack`, `mx-grow`, `mx-scroll` | Type and layout helpers |

## Helpers (JavaScript, global `mx`)

| Function | What it does |
|---|---|
| `mx.h(tag, attrs, ...children)` | Builds an element. Strings are inserted as text, never HTML. `icon: 'name'` prepends an icon. |
| `mx.icon(name)`, `mx.addIcons({name: 'path'})` | 24×24 stroked SVG icons. 76 ship in `icons.js`. `<span data-icon="bank">` is filled in automatically. |
| `mx.money(n, currency)`, `mx.describe(error)`, `mx.titleCase(s)` | Formatting |
| `mx.status(text, kind)` | Writes `#status` in the footer (`good`, `bad`, `warn`) |
| `mx.segmented`, `mx.stepper`, `mx.meter` / `mx.setMeter`, `mx.keyHints`, `mx.toast` | Components built from the classes above |
| `mx.preserveFocus(fn)` | Re-render without losing keyboard focus. Give re-created controls a stable `data-key` or `id`. |
| `mx.onEscape(fn)`, `mx.onPage(fn)` | Esc (pad B) and PageUp/PageDown (pad LT/RT) handlers. The newest handler runs first; return `false` from an Esc handler to pass it on. |
| `mx.close()` | `msix.ui.close()` when hosted |

## Keyboard, mouse and controller

The game maps a controller to keys (C010):

| Pad | Key | Effect in kit pages |
|---|---|---|
| D-pad | Arrow keys | Move focus to the nearest control in that direction (spatial navigation) |
| A | Enter | Activate the focused control |
| B | Esc | `mx.onEscape` handler: close or go back |
| X | Space | Toggle or activate |
| LB / RB | Shift+Tab / Tab | Previous or next control in document order |
| LT / RT | PageUp / PageDown | `mx.onPage` handler: previous or next tab or category |

Details:
- Text fields keep Left/Right for the caret until it reaches an edge.
- Selects change value with Left/Right.
- Range sliders and steppers change value with Left/Right.
- Inside an element marked `data-mx-modal` (dialogs), arrows and Tab stay within it.
- `data-mx-arrows="native"` opts an element out of spatial navigation.
- Focus rings show only for keyboard and pad use (`:focus-visible`).
- Use real `<button>` elements for anything clickable, so mouse, keyboard and pad all reach it.

## Responsive layout

| Interface | Sizes |
|---|---|
| Panels | Designed for the game's 980×620 CSS px (characters 1000×660). They degrade to about 840×460 (1280×720 at 150 % scaling): fixed side columns narrow and every pane scrolls. Below 760 px wide the bank becomes one scrolling column; the other examples keep their side columns, so build a one-column layout if your panel can be narrower. |
| HUD and notifications | Cover the window. Sizes are in rem and the root size follows the window height (`clamp(11px, 1.6vh, 26px)`), so they keep their proportions from 1280×720 to 4K and on 4:3 or ultrawide windows. |

The host applies the display scale, so CSS pixels stay logical.

## HUD fields

`hud.status` and `hud.snapshot` carry health, armor, cash, bank, job, time, heading and
street. In SixM (C016) the HUD is modular: the server's `ui.profile` names its `hud_modules`
(`vitals`, `location`, `needs`, `voice`, `vehicle`, `economy`; freeroam: `vitals` and `vehicle`),
and the status line (server, state, round-trip latency, players, from `sixm.session.get` and
`sixm.session.changed`) is always shown. Health and armour come from `hud.snapshot` and
`player.vitals` with their maxima; until a value arrives the bar shows a dash, never zero. A
`loading` reply is asked again when the session becomes connected (and at most three times
more, after 1, 2 and 4 s). Everything sits at the top right, clear of the game's minimap.
Without a SixM session (the demo host) every module is on and the status line is hidden. The
ordering rules live in `resources/hud/state.js` and are tested by `tests/hud-state.test.mjs`.
The example HUD also shows these optional members, each block appearing once its first value
arrives:

| Field | Values | Shown as |
|---|---|---|
| `hunger`, `thirst`, `stamina` | 0–100 | Square tiles that fill from the bottom, under the health and armor bars |
| `voice`, `talking` | `whisper` / `normal` / `shout`, boolean | Voice tile |
| `speed`, `speed_unit`, `fuel`, `gear`, `seatbelt` | number (null hides the block), string, 0–100, string or number, boolean | Vehicle block, bottom right |

### SixM Online modules (HUD 1.2.0)

`online-state.js` (tested by `tests/online-state.test.mjs`) turns the `online.*` script events
(`online.*`) into display data; `online.js` draws it. Every field
is type- and range-checked, strings are stripped of control and bidi characters and clipped, and
text only reaches the page through `textContent`.

| Module | Shows | Data |
|---|---|---|
| `cash` | Cash only, for 6 s after it changes (no bank, no job) | `wallet.changed`, `hud.status` |
| `rank` | Rank badge and RP bar under the column; "+N RP"; "RANK UP n" banner top centre for 3 s | `online.rank.changed` |
| `objective` | One line bottom centre; a distance only once a player position reaches the HUD | `online.objective` |
| `race` | Lobby (TRIAL for `mode: "foot"`, else RACE), 3-2-1-GO, race box (position, lap, checkpoint, time), results card | `online.race.*`, `online.activity.result` (proposed) |
| `combat` | Kill feed (5 entries, 6 s), weapon box above the vehicle, LOCK and MISSILE INCOMING | `online.kill`, `online.weapon`, `online.lock`, `online.missile` |
| `menu` | Profile, Activities (Join/Leave), Session, local Settings; the status line stays minimal | script functions `online.profile`, `online.activities.*`, `online.session` |

`online.notify` toasts (left, above the minimap) need no module. Native first: when
`sixm.session.changed` carries `native: {objective, race, notifications, health}` with a flag set
to `true`, the game draws that element and the CEF HUD leaves it out (`HudState.cefDraws`).
Notifications covers the toasts, "+RP" and the rank-up banner; health covers both bars.

The SDK has no hotkey API: the game owns the keyboard. It should bind M, send the app event
`online.menu {open: true}` and give the HUD view input; the page answers `online.menu.close`
when the player closes it. With focus, the page also reacts to M, Esc, arrows and Q/E itself.

## Previewing without the game

```powershell
node examples/ui/preview/serve.mjs
```

Open http://127.0.0.1:8790/. Pages run in a normal browser against `preview/mock.js`, a
synthetic copy of the demo server. `scene.html?show=bank` composes the HUD, one panel and
the notifications over a stand-in backdrop at the game's panel sizes. Query parameters:
- `w` and `h`: panel size;
- `toasts`, `dialog`, `vehicle`, `extras`: sample notifications, a dialog, vehicle and extra HUD data;
- `chars=0`: first visit, with no characters yet;
- `profile=online` (SixM Online profile), `online=<scene>` (`all`, `rank`, `objective`, `lobby`, `countdown`, `race`, `trial`, `result`, `trial-result`, `notify`, `combat` with `combat=1`), `menu=<section>`, `native=<element,...>`. Screenshots: `docs/ui/screenshots/sixm-online/`.

The mock is a layout aid only. Behaviour is checked against the C++ synthetic server by
`msix_ui_demo_host --selftest` (WebView2) and `ui.demo.cef.selftest` (CEF).
