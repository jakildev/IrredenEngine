# creations/launcher/ — IRLauncher

The engine's GUI hub: browse the checkout's creations and those of its
configured worktrees, build and run them, open them in the IDE. Contract: [`docs/design/engine-launcher.md`](../../docs/design/engine-launcher.md).
Humans start it with `ir-launcher` ([`docs/agents/BUILD.md`](../../docs/agents/BUILD.md)
§"Launcher"); scripts launch it only through `ir-run` / `fleet-run`.

## Validators

```bash
fleet-luajit creations/launcher/test/project_browser.lua
fleet-luajit creations/launcher/test/catalog_scroll.lua
fleet-luajit creations/launcher/test/text_scale_layout.lua
fleet-luajit creations/launcher/test/launch_descriptor.lua
fleet-luajit creations/launcher/test/update_status.lua
fleet-luajit creations/launcher/test/checkouts.lua
fleet-luajit creations/launcher/test/source_rows.lua
fleet-build --target IRLauncher
fleet-build --target IRLuaWidgetsDemo            # run_hand_off hands off to it
python3 scripts/gui-verify.py IRLauncher -- --gui-session <session> --gui-layout-check \
    --catalog-root creations/launcher/test/fixture_root
python3 scripts/gui-verify.py IRLauncher -- --gui-session checkout_follow --gui-layout-check
python3 scripts/gui-verify.py IRLauncher -- --gui-session multi_root --gui-layout-check
python3 scripts/gui-verify.py IRLauncher -- --gui-session run_freshness --gui-layout-check
python3 scripts/render-verify.py --target IRLauncher
bash scripts/fleet/tests/run_all.sh --only ir_launcher
bash scripts/fleet/tests/run_all.sh --only launcher_shortcut   # Windows start; on-screen cases are opt-in
python3 scripts/launcher-icon.py --check
```

Sessions: `catalog_tree`, `checkout_overflow`, `details_build`, `details_package`, `run_hand_off`,
`settings_roundtrip`, `asset_preview`, `thumbnail_chain`, `update_status`,
`checkout_switch`, and `dockspace_roundtrip` (`session_shots.hpp`) take the fixture
`--catalog-root`; `multi_root` and `run_freshness` take none and generate their
own base. `run_hand_off` needs the `ir-run` beside this checkout's sources
on PATH first, or an `ir-run` that knows `--result-file`. `layout_close` then
`layout_reopen` prove the panel sizes survive a close: run them back to back,
since every other scripted run clears the store they share. `checkout_follow`
also generates its own base.

`--config-preset test/presets/text_scale_1.lua` (or `_2`) pins the text scale,
which otherwise follows the display; a layout change passes every session at both.

## Layout

- `main_lua.cpp` — pipelines, the tool root (`IR_LAUNCHER_ROOT`, set before
  any script), the launcher-local `IRLauncher` table (`selectRoot`,
  `spawnBaseTool`), the session assertions.
- `main.lua` — the app: catalog, Build / Package / Run / editor flows, keyboard,
  systems.
- `session_shots.hpp` — the session shot tables; `session_targets.hpp` — their
  click targets: a control's name, resolved to its live position when the
  pointer moves.
- `scripts/launcher_layout.lua` — the dock tree's leaf-relative widget geometry.
- `scripts/catalog_view.lua`, `details.lua`, `log_panel.lua`, `settings.lua`,
  `checkout_page.lua` (the branch chooser), `assets.lua` — one zone each;
  `scripts/widget_list.lua` is the shared
  destroy-and-empty helper for a zone's widget ids.
- `scripts/update_status.lua` — turns the status file `IR_SUPERVISOR_STATUS`
  names, or `--update-failed` without one, into the header row.
- `scripts/checkouts.lua` — the nested checkouts `IR_SUPERVISOR_CHECKOUTS`
  reports: the Settings page, the log lines, and when to rescan.
- `install-shortcut.ps1`, `windows-starter.cs` — the Windows Start menu
  shortcut and the windowed program it targets; `irreden.ico` (written by
  `scripts/launcher-icon.py`, never by hand) and `launcher.rc` — the icon.
- `test/fixture_root/` — the catalog the sessions and the reference show;
  `test/checkout_follow/` — the two branches `checkout_follow` moves between;
  `test/stub_bin/ir-build` — the build tool `details_build` and
  `details_package` run;
  `test/stub_editors/` — the whole PATH `settings_roundtrip` and `catalog_tree`
  see (`code` only);
  `test/multi_root/` — the base and worktree `multi_root` copies into its run
  directory; `test/run_freshness/` — the manifests `run_freshness` copies and
  dates; `test/stub_bin/ir-run` — the hand-off target both record.

## Gotchas

- **The `perf` group is listed with Fixtures off.** Other fixture-tier creations
  appear with a typed filter or when Fixtures is on.
- **Only one child at a time.** A Build, an editor launch and a Run share the
  engine's single tool slot; `handOff` raises while a tool run is live, so Run
  on an unbuilt or out-of-date target waits for its Build to exit.
- **Widgets are rebuilt outside system ticks.** The Lua systems hand their
  work to `IREntity.deferredCall`; a direct rebuild inside a tick would create
  entities mid-iteration.
- **Scripted runs reset the settings store.** Any `--auto-screenshot` run
  starts from an empty `save_files/launcher_scripted.irkv`. Interactive settings stay in
  `save_files/launcher.irkv`, so saved favourites never move the rows a session clicks
  or the captured reference. `layout_reopen` alone keeps the store it finds.
- **A close stores the panel layout and nothing else** (`IRLauncher.onClose`).
  Saving on each drag would turn Revert into a no-op; calling `settings.save`
  at close would commit edits the Settings panel has not saved.
- **The update exit code is 86 and the branch-switch exit code is 87**, each in
  both `main_lua.cpp` and `ir-launcher`. The launcher never runs git: it writes
  the request file and the supervisor checks it against its own lists.
- **Every creation action re-selects its root first** (`app.confirmRoot`):
  process work follows the active root, while every catalog path stays
  base-relative. A new action that skips it runs in whatever root is active.
- **One configured root renders the v1 tree and header.** The root tier and
  the picker appear at two roots, so v1 sessions and the reference never
  see them.
- **Text scales with the display; the dock tree does not.** A length that holds
  text is a measured extent plus padding, and a caption goes through `L.fit` /
  `L.fitTail` / `L.pick`.
- **The first layout is provisional.** Native extents exist only after the first
  RENDER, so `reflow` lays every zone out again when `L.refreshMetrics()` reports
  a change. State that must survive a relayout lives on the zone, not a widget.
- **A session clicks what `WidgetList.mark` names.** A new clickable control a
  session needs is marked where it is built; never click a position.
- **The application id `dev.jakil.irreden.launcher` is in three places**:
  `config.lua`, `windows-starter.cs` and `install-shortcut.ps1`. The taskbar
  groups the launcher with its shortcut only while all three agree.
- **Never run `install-shortcut.ps1` without both folder parameters in a
  test.** Its defaults are the user's own Start menu and `%LOCALAPPDATA%`.
