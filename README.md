# winex11 popup management reproducer

A minimal Win32 program that reproduces a `winex11.drv` window-management bug:
a captionless popup that carries `WS_SYSMENU` is handed to the window manager,
which moves it, and a toolkit that positions menus and their drop shadows partly
off-screen sees its own chrome move and dismisses the menu.

The bug is not specific to one application. It has been hit by JUCE-based audio
software (Arturia MiniFreak V, rekordbox) and by SDL on the Wayland driver
([FreeRDP #13713](https://github.com/FreeRDP/FreeRDP/issues/13713)).

## The defect

`is_window_managed()` in `dlls/winex11.drv/window.c` contains:

```c
if (style & WS_POPUP)
{
    /* popup with sysmenu == caption are managed */
    if (style & WS_SYSMENU) return TRUE;
    ...
}
```

A `WS_POPUP|WS_SYSMENU` window has no caption unless it also carries
`WS_CAPTION`, but it is treated as one and given to the window manager. When
that window is mapped at a negative x, a window manager that keeps windows
on-screen (KWin, Mutter) clamps it to x=0. Menus built this way are often
painted as a 14px drop shadow at x=-13 plus the visible menu, so the clamp moves
the chrome out from under the pointer and the application closes the menu
almost immediately.

Windows never gives a window manager ownership of a window like this, and
`get_mwm_decorations_for_style()` in the same file already returns no
decorations for `WS_EX_TOOLWINDOW` and `WS_EX_LAYERED` windows: winex11 is
inconsistent about whether those ex-styles mean chrome.

## Build

Any mingw-w64 toolchain works:

```console
$ make
```

On NixOS the mcfgthread library has to be on the linker path:

```console
$ nix shell nixpkgs#pkgsCross.mingwW64.stdenv.cc
$ make LDFLAGS="-L$(nix eval --raw nixpkgs#pkgsCross.mingwW64.windows.mcfgthreads.outPath)/lib"
```

## Run

Run it on a desktop that has a window manager. The defect is the window
manager's response to Wine's `override_redirect` choice, so a bare X server will
not show it.

```console
$ wine winex11-popup-repro.exe
$ wine winex11-popup-repro.exe --only A --hold 9000   # inspect with xwininfo
```

Each case creates a 14x14 popup at `x = -13` (one pixel on-screen), shows it with
`SW_SHOWNOACTIVATE`, and reports where `GetWindowRect()` says it ended up after
the window manager had a chance to act. A second probe moves the mapped window
to `x = -13` with `SWP_NOACTIVATE` and reports that too.

## Cases

| Case | Styles | Expectation |
|------|--------|-------------|
| A | `WS_POPUP\|WS_SYSMENU`, `WS_EX_TOOLWINDOW` | should stay at -13 |
| B | `WS_POPUP\|WS_SYSMENU`, `WS_EX_LAYERED` | should stay at -13 |
| C | `WS_POPUP`, `WS_EX_TOOLWINDOW` | control: never managed, must stay |
| D | `WS_POPUP\|WS_SYSMENU`, no ex-style | still managed; the scope boundary |
| E | `WS_POPUP\|WS_SYSMENU\|WS_MINIMIZEBOX`, `WS_EX_TOOLWINDOW\|WS_EX_TOPMOST` | FreeRDP's shape; should stay at -13 |

## Measured result

Wine 11.21 (Staging) from the same nixpkgs build, with and without the
candidate winex11 fix, KWin 6.8.3 on Wayland with XWayland, NixOS 27.05.
Full output is in [`results/`](results/).

| Case | Unpatched | Patched |
|------|-----------|---------|
| A | **moved to 0** | stays at -13 |
| B | **moved to 0** | stays at -13 |
| C | stays at -13 | stays at -13 |
| D | moved to 0 | moved to 0 |
| E | **moved to 0** | stays at -13 |

The X11 side confirms the mechanism rather than just the symptom:

```console
# unpatched: Wine created a managed window, KWin moved it
$ xwininfo -id <xid> | grep -E 'Absolute upper-left X|Override Redirect'
  Absolute upper-left X:  0
  Override Redirect State: no

# patched: Wine created an override-redirect window, KWin left it alone
$ xwininfo -id <xid> | grep -E 'Absolute upper-left X|Override Redirect'
  Absolute upper-left X:  -13
  Override Redirect State: yes
```

Case D is the residual bug: a captionless popup with no chrome ex-style is still
moved, and native Windows would keep it at -13 as well. The candidate patch is
deliberately narrow and only reclassifies the tool-window and layered cases, to
match what `get_mwm_decorations_for_style()` already does; treating every
captionless popup as unmanaged is a wider change with more regression risk.

Native Windows behaviour in the table is expected from Windows semantics, not
measured here; running the program on Windows is a useful cross-check.

## Related reports

- [FreeRDP #13713](https://github.com/FreeRDP/FreeRDP/issues/13713): an
  autocomplete list "flashes up centred and closes immediately, and the main
  window loses focus"; it works without `WS_SYSMENU`.
- [MrNorm/rekordbox-wine](https://github.com/MrNorm/rekordbox-wine): the same
  measurement for rekordbox 7.2.18 (JUCE 8) on Wine 11.15 with KWin, in
  `docs/investigation/JOURNAL.md` and
  `upstream/patches/0005-winex11-popup-not-managed.patch`.
- Arturia MiniFreak V (JUCE) under Wine 11.21 with KWin: menus opened and closed
  immediately; fixed by the same patch.

The FreeRDP report is on the **Wayland** driver, so `winewayland.drv` may share
the defect. Running this program under that driver would confirm it.

## License

LGPL-2.1-or-later, matching Wine, so the program can be attached to a Wine bug
report and reused in Wine's tree.
