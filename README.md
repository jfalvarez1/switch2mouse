# switch2mouse: Nintendo Switch 2 and Switch 1 Pro Controller as a mouse on Windows

Use a **Nintendo Switch 2 Pro Controller** or a **Switch 1 Pro Controller** (wired, USB) as a mouse on Windows, without Steam.
One small C file, a settings file and two short install scripts. No drivers to install, no network
access, nothing runs in the background except switch2mouse itself (about 100 KB, most of it icons).

![Default controls with lines from each action to its button or stick. Home is unassigned.](docs/controls-blue-glass.png)

**Every button is remappable**, including each D-pad direction and both stick clicks.
Right-click the tray icon → **Edit settings**. Under `[buttons]`, enter an action after `=` and save.
For example, set `ZL = mouse_back` and `ZR = mouse_forward` for browser navigation.
See [Configuration](#3-configuration) for all actions.

| Control | In mouse mode (default settings) |
|---|---|
| Left stick | Move the cursor |
| Right stick | Scroll (up/down and left/right) |
| B | Left click (hold to drag) |
| A | Right click |
| R | Middle click (opens a link in a new tab, closes a tab) |
| Left stick click | Ctrl+click (opens links in a new tab, or in terminals that need Ctrl+click) |
| Capture | Switch between mouse mode and controller mode |

[View the detailed button diagram and example settings](docs/controls.svg).

<!-- After changing defaults, update docs/controls-blue-glass.png separately and run python docs/make_controls_svg.py to refresh the detailed diagram. -->

In **controller mode** switch2mouse does nothing with your input, so games read the controller as usual.
The controller's player lights show the mode: **all four lit = mouse mode**, **one lit = controller mode**.
So does the tray icon: a **green controller with a mouse pointer** in mouse mode, a **blue controller without
one** in controller mode, and a **grey outline** of a controller when none is connected.

![switch2mouse icons: the program icon, a green gamepad with a big white mouse pointer, and the three tray icons on a light and a dark taskbar](icon/preview.png)

The icons are drawn by `icon/make_icons.ps1`; run
`powershell -NoProfile -ExecutionPolicy Bypass -File icon\make_icons.ps1` after changing them.

Tested on Windows 11 with a Switch 2 Pro Controller and a Switch 1 Pro Controller connected by USB cable.

---

## Contents

1. [Quick start](#1-quick-start)
2. [Everyday use](#2-everyday-use)
3. [Configuration](#3-configuration)
4. [Start with Windows](#4-start-with-windows)
5. [Uninstall](#5-uninstall)
6. [Troubleshooting](#6-troubleshooting)
7. [Security and privacy](#7-security-and-privacy)
8. [How it works](#8-how-it-works)

---

## 1. Quick start

### 1.1 Get a C compiler (one time)

switch2mouse is shipped as source code, so you compile it yourself. That takes about a minute.

1. Install **MSYS2** from <https://www.msys2.org/>. Keep the default folder, `C:\msys64`.
2. Open **MSYS2 UCRT64** from the Start menu and run:
   ```
   pacman -S mingw-w64-ucrt-x86_64-gcc
   ```
   Answer `Y` when asked.

### 1.2 Download switch2mouse

Either click **Code → Download ZIP** on this page and extract it, or:

```
git clone https://github.com/jfalvarez1/switch2mouse.git
```

### 1.3 Build

Double-click **`build.cmd`** in the switch2mouse folder. It creates `switch2mouse.exe` next to it.

If MSYS2 is not in `C:\msys64`, open `build.cmd` in Notepad and change the `set PATH=` line.

Optional: `tests\run.cmd` builds and runs the tests: the `switch2mouse.ini` reader, the Start at sign-in
entry, the switch to controller mode for games, closing for an anti-cheat, and the Switch 1 Pro Controller's
startup, reports and cursor movement. They need no controller and never move your real cursor. A small label may flash in the
corner of the screen.

### 1.4 Install (recommended)

Double-click **`install.cmd`** and click **Yes** on the Windows permission prompt.

This:

- copies `switch2mouse.exe` and `switch2mouse.ini` to `C:\Program Files\switch2mouse\` (an existing
  `switch2mouse.ini` there is kept, so reinstalling does not reset your settings)
- removes an older install made under the project's earlier name, **padmouse** (its scheduled task,
  Program Files folder and desktop shortcut), and keeps its `padmouse.ini` settings
- creates a scheduled task named **switch2mouse** that starts it **with administrator rights, without a
  prompt every time**
- puts a **switch2mouse** shortcut on your desktop
- starts switch2mouse

Why administrator rights? Windows does not let a normal program move the mouse or click inside windows
that run as administrator (Task Manager, installers, admin terminals). Running switch2mouse as administrator
fixes that. See [Security and privacy](#7-security-and-privacy) for what this does and does not allow.

> **Caveat: switch2mouse cannot answer Windows permission prompts.** Even as administrator it cannot move
> the cursor or click on a "Do you want to allow this app to make changes to your device?" prompt.
> Keep a real mouse or keyboard nearby for those. See
> [Permission prompts](#61-permission-prompts-cannot-be-used-with-switch2mouse).

### 1.5 Use it

Plug in the controller with a USB cable that carries data. Within a second or two the lights switch to
**all four lit**, and the left stick moves the cursor.

> Prefer not to install? Just run `switch2mouse.exe` from the build folder. Everything works, except it
> cannot click inside windows running as administrator.

---

## 2. Everyday use

- **Start:** double-click the **switch2mouse** shortcut on the desktop. If it is already running, nothing
  new opens.
- **Toggle mode:** press **Capture**. You get three signs of the new mode: a small label pops up in the
  bottom-right corner for 2 seconds ("Mouse mode" / "Controller mode"), a short two-note sound plays
  (rising = mouse mode, falling = controller mode), and the lights change. All three can be changed or
  turned off; see [Configuration](#3-configuration).
- **Tray icon:** switch2mouse shows a small icon in the notification area (you may need to click the `^`
  arrow to see it). It shows the mode (green with a pointer = mouse, blue = controller, grey outline =
  not connected); hover over it for the same in words, and **left-click** it to toggle the mode.
  **Right-click** it for **Edit settings**, **Start at sign-in** and **Exit switch2mouse**.
- **Games:** when a game comes to the front, switch2mouse goes to controller mode by itself, and back to mouse
  mode when you leave the game. When an anti-cheat starts, switch2mouse closes; start it again after the game.
  See [3.7](#37-games-automatic-controller-mode).
- **Unplugging:** you can unplug and replug the controller at any time; switch2mouse wakes it up again
  automatically.

---

## 3. Configuration

All settings live in **`switch2mouse.ini`**, a plain text file next to `switch2mouse.exe`. No rebuilding needed.

**To change settings:** right-click the tray icon → **Edit settings**. Notepad opens the file. Change it,
**save**, and switch2mouse picks up the change within a second. If a line has a mistake, switch2mouse shows a
message naming the line, and ignores just that line.

Where the file is:

- installed with `install.cmd`: `C:\Program Files\switch2mouse\switch2mouse.ini`. Only administrators can change
  files there (see [Security](#7-security-and-privacy)), so your editor needs administrator rights to
  save it. **Edit settings** starts Notepad from switch2mouse, which runs as administrator. If Notepad
  still says it cannot save, start Notepad with **Run as administrator** and open the file from there.
- not installed: next to `switch2mouse.exe` in the folder you built it in.

If the file is missing, switch2mouse uses the defaults shown below. To reset an installed copy to the
defaults, delete `C:\Program Files\switch2mouse\switch2mouse.ini` and run `install.cmd` again.

Lines starting with `;` are comments.

### 3.1 `[mouse]`: speed and feel

| Setting | Default | What it does |
|---|---|---|
| `cursor_speed` | `1600` | Cursor speed in pixels per second with the stick pushed all the way (1 to 20000). |
| `curve` | `2.0` | How speed grows with tilt (0.2 to 5). `1` = straight line; `2`–`3` = slow and precise near the center, fast at the edge. |
| `deadzone` | `0.12` | Part of the stick's travel near the center that is ignored (0 to 0.9; 0.12 = 12 %). Raise it if the cursor drifts by itself. |
| `scroll_speed` | `1200` | Scroll speed at full tilt in wheel units per second (0 to 20000). 120 units = one notch of a mouse wheel. |
| `scroll_step` | `30` | Smallest scroll step sent at once (1 to 120). Use `120` for old programs that only understand whole notches. |
| `start_in_mouse_mode` | `1` | `1` = start in mouse mode, `0` = start in controller mode. Read when switch2mouse starts. |

Windows' own pointer settings (**Settings → Bluetooth & devices → Mouse → Mouse pointer speed**, and
"Enhance pointer precision") also affect the cursor, the same way they affect a real mouse.

### 3.2 `[sticks]`: which stick does what

| Setting | Default | Values |
|---|---|---|
| `cursor` | `left` | `left`, `right` or `none` |
| `scroll` | `right` | `left`, `right` or `none` |

For example `cursor = right` and `scroll = left` swaps the sticks.

### 3.3 `[buttons]`: mapping

Each line is `button = action`:

```ini
[buttons]
B = left_click
A = right_click
R = middle_click
LSTICK = ctrl+left_click
CAPTURE = toggle
```

The included file has a line for each button. Leave the action blank (for example, `HOME =`) to unmap it.
If your `[buttons]` section is missing a button, add its line to assign it. Omitted buttons are unassigned.
Button actions work only in mouse mode, except `toggle`, which works in both.

**Buttons**

| Name | Button | Name | Button |
|---|---|---|---|
| `A` `B` `X` `Y` | Face buttons | `UP` `DOWN` `LEFT` `RIGHT` | D-pad |
| `L` `R` | Shoulder buttons | `PLUS` `MINUS` | + and − |
| `ZL` `ZR` | Triggers | `HOME` `CAPTURE` | Home and Capture |
| `LSTICK` `RSTICK` | Pressing a stick in | `C` | C button |
| `GL` `GR` | Back buttons | | |

`C`, `GL` and `GR` are only on the Switch 2 Pro Controller. All the others work on both controllers.

**Actions**

| Kind | Names |
|---|---|
| Mouse buttons | `left_click` `right_click` `middle_click` `mouse_back` `mouse_forward` |
| Letters and digits | `a` … `z`, `0` … `9` |
| Function keys | `f1` … `f24` |
| Other keys | `enter` `esc` `tab` `space` `backspace` `delete` `insert` `home` `end` `pageup` `pagedown` `up` `down` `left` `right` `printscreen` `menu` |
| Media keys | `volume_up` `volume_down` `mute` `play_pause` `next_track` `prev_track` `browser_back` `browser_forward` `browser_refresh` |
| Modifiers | `ctrl` `shift` `alt` `win` |
| Mode | `toggle`: switch between mouse mode and controller mode |

Combine keys with `+`: up to four keys plus one mouse button, for example `ctrl+left_click`, `alt+tab`,
`ctrl+shift+t` or `win+d`. Upper or lower case does not matter.

**Holding:** while you hold the controller button, the keys and mouse button stay held, and they are
let go in reverse order when you release it. So holding B drags, and holding a button set to `alt+tab`
keeps the app switcher open.

**Stick clicks:** when `LSTICK` or `RSTICK` is mapped to something, that stick stops moving the cursor
(or scrolling) while you press it in, so pressing the stick does not nudge the cursor off a link.

**More examples**

```ini
ZL = mouse_back          ; browser back
ZR = mouse_forward       ; browser forward
X = enter
Y = esc
L = ctrl+w               ; close tab
RSTICK = ctrl+t          ; new tab
MINUS = alt+tab
PLUS = win
UP = volume_up
DOWN = volume_down
HOME = toggle            ; toggle with Home as well as Capture
```

Prefer the clicks on the shoulder buttons? Set `L = left_click`, `R = right_click` and
`ZR = middle_click`. Clear the actions for `A` and `B` if you want to free them up.

Good buttons for `toggle` are ones games rarely use (Capture, C, Home), because in controller mode the
game still sees that press too.

The A/B/X/Y names come from the button positions used by SDL's driver (bottom = B, right = A,
left = Y, top = X). If two of them seem swapped on your controller, swap them in the file.

### 3.4 `[lights]`

| Setting | Default | What it does |
|---|---|---|
| `mouse_mode` | `0xf` | Light pattern in mouse mode (all four) |
| `controller_mode` | `0x1` | Light pattern in controller mode (one) |

Each of the four lowest bits is one light, so any value from `0x0` (all off) to `0xf` (all on) works.

With a Switch 2 Pro Controller, while another program that talks to the controller directly is open (for
example the Dolphin emulator), Windows lets only that program set the lights, so they do not change when you toggle. switch2mouse keeps
trying once a second and the lights catch up as soon as that program closes. The label and the sound
still show the mode in the meantime.

### 3.5 `[overlay]`: on-screen status label

| Setting | Default | What it does |
|---|---|---|
| `show` | `toggle` | `toggle` = pop up for a moment when the mode changes; `always` = stay on screen all the time (it then also shows "Controller not connected" when the controller is unplugged); `off` = never |
| `seconds` | `2` | How long the label stays up after a toggle (0.5 to 30). Used with `show = toggle`. |
| `position` | `bottom-right` | `bottom-right`, `bottom-left`, `top-right`, `top-left`, `bottom-center` or `top-center`. It sits just inside the screen edge, above the taskbar. |
| `font_size` | `12` | Text size in points (8 to 48). |

The label is click-through and never takes the keyboard focus, so it cannot get in the way of what you
are doing. It shows on the main screen. While switch2mouse sees a game in front
([3.7](#37-games-automatic-controller-mode)), the label stays hidden, even with `auto_controller_mode = 0`.
The sound and the lights still tell you the mode.

### 3.6 `[sound]`

| Setting | Default | What it does |
|---|---|---|
| `toggle` | `1` | `1` = short two-note sound when the mode changes (rising = mouse mode, falling = controller mode); `0` = silent |

### 3.7 `[games]`: automatic controller mode

| Setting | Default | What it does |
|---|---|---|
| `auto_controller_mode` | `1` | `1` = controller mode while a game is in front, and back to mouse mode after it; `0` = only change the mode by hand |
| `close_for_anti_cheat` | `1` | `1` = switch2mouse closes when an anti-cheat starts; `0` = it keeps running |

Both are on even if your `switch2mouse.ini` is older and does not have them.

- **What counts as a game:**
  - a window that covers its whole screen and has no title bar, or any window that covers its screen while
    Windows reports full-screen Direct3D;
  - in a window too: a program with the same file name as one Windows has recorded as a game on this PC;
  - in a window too, while Steam says a game is running: a program that Steam started, itself or through a launcher.
- **What does not**, unless Windows or Steam knows it as a game: the desktop, Start and Task View, the screen
  savers that come with Windows, File Explorer, Windows Terminal and the console, newer Windows apps such as
  Photos, Chrome- and Firefox-based browsers and apps built on them, MPC-HC, SumatraPDF, JPEGView, Zed,
  PowerPoint slide shows and Remote Desktop.
- **Games it can miss:** games in a window or built on a browser engine (Electron or NW.js) that neither Windows
  nor Steam knows, Steam games whose launcher has closed before the game came to the front, and possibly some
  Microsoft Store games. Press your `toggle` button before playing those.
- **Another program can be taken for a game:** for example a different full-screen video player, a browser that
  Steam opened while a game runs, or the menus of an emulator such as Dolphin. Press `toggle` to get mouse mode
  back; switch2mouse then leaves the mode alone until you leave that program or another game comes to the front.
- **`toggle` does nothing for 2 seconds after switch2mouse has noticed a game**, or has gone back to mouse mode
  after one, so that pressing it out of habit when a game starts does not turn mouse mode back on. A click on the
  tray icon always works.
- switch2mouse looks at the front window 20 times a second, so it switches almost at once. Mouse mode comes
  back about half a second after you leave the game, and only if it was on before.
- **Anti-cheat:** once a second, switch2mouse looks for the programs of Easy Anti-Cheat, BattlEye, EA Javelin
  Anticheat, Riot Vanguard and FACEIT. When one is running, it lets go of the controller, shows a notice (which
  Windows may hold back during a game) and closes. **It does not come back by itself:** start it again after the
  game. If one is already running when you start switch2mouse, it tells you so and does not start. Riot Vanguard
  can be set to start with Windows; then switch2mouse does not start until you exit Vanguard or set
  `close_for_anti_cheat = 0`. It does not look for other anti-cheats, such as Valve's VAC or PunkBuster.

---

## 4. Start with Windows

Right-click the tray icon and click **Start at sign-in**. A check mark means switch2mouse starts by itself
when you sign in; click it again to turn that off.

Windows lists it too, with an on/off switch, in **Settings → Apps → Startup** and in **Task Manager →
Startup apps**. All three change the same setting.

You can also turn it on while installing: open a terminal in the switch2mouse folder and run

```
install.cmd -StartAtLogon
```

Running `install.cmd` without the option leaves your choice as it is.

When started at sign-in it still runs with administrator rights, without a prompt: the copy Windows starts
hands over to the scheduled task (see [How it works](#8-how-it-works)).

---

## 5. Uninstall

Double-click **`uninstall.cmd`** and click **Yes** on the permission prompt. It stops switch2mouse and removes
the scheduled task, `C:\Program Files\switch2mouse\`, the desktop shortcut and the Start at sign-in entry.
Your downloaded source folder
is not touched; delete it yourself if you like.

---

## 6. Troubleshooting

| Problem | What to do |
|---|---|
| Nothing happens, lights don't change | Make sure it is plugged in by **USB** (Bluetooth is not supported) with a cable that carries data, not a charge-only cable. Check that switch2mouse is running (tray icon). Unplug and replug the controller. |
| A Switch 1 Pro Controller lights up but Windows never lists it | It may be stuck on a request Windows sends to new USB devices; see [6.2](#62-a-switch-1-pro-controller-lights-up-but-never-connects). |
| Cursor stops working while a "Do you want to allow this app to make changes" prompt is open | Expected; see [6.1](#61-permission-prompts-cannot-be-used-with-switch2mouse). Answer the prompt with a real mouse or keyboard. |
| Cursor stops working over Task Manager or other admin windows | switch2mouse is running without administrator rights. Use `install.cmd`, then start switch2mouse from the desktop shortcut. |
| "switch2mouse is already running" | It is already in the tray. Right-click the tray icon → Exit switch2mouse first if you want to restart it. |
| Lights do not change when toggling | Another program that talks to the controller directly (for example Dolphin) is open; see [3.4](#34-lights). The label and sound still show the mode. |
| It goes to controller mode by itself | It takes the program in front for a game; see [3.7](#37-games-automatic-controller-mode). Press `toggle` (Capture) to get mouse mode back, or set `auto_controller_mode = 0`. |
| It stays in mouse mode in a game | It did not notice the game; see [3.7](#37-games-automatic-controller-mode). Press `toggle` (Capture). |
| `toggle` (Capture) does nothing when a game starts or closes | On purpose, for 2 seconds; see [3.7](#37-games-automatic-controller-mode). Press it again after that, or click the tray icon. |
| switch2mouse closed by itself, or says an anti-cheat is running | On purpose; see [3.7](#37-games-automatic-controller-mode). Start it again after the game. |
| Cursor drifts by itself | Raise `deadzone` in `switch2mouse.ini` (for example to `0.18`). |
| Too fast or too slow | Change `cursor_speed` in `switch2mouse.ini`, or Windows' pointer speed setting. |
| A button does nothing | In mouse mode, only buttons listed under `[buttons]` in `switch2mouse.ini` do something. Check the spelling; switch2mouse shows a message for lines it cannot read. |
| Notepad cannot save `switch2mouse.ini` | The installed file is in Program Files. Start Notepad with **Run as administrator** and open `C:\Program Files\switch2mouse\switch2mouse.ini`. |
| `build.cmd` fails or prints nothing | MSYS2 or its gcc is missing, or MSYS2 is not in `C:\msys64`. See [1.1](#11-get-a-c-compiler-one-time) and [1.3](#13-build). |
| `install.cmd` says switch2mouse.exe was not found | Run `build.cmd` first. |

### 6.1 Permission prompts cannot be used with switch2mouse

When something asks for administrator rights, Windows shows the "Do you want to allow this app to make
changes to your device?" prompt (User Account Control). While it is open, **switch2mouse cannot move the
cursor, click or press keys**, even when installed as administrator. When the prompt closes, switch2mouse
works again by itself.

This is deliberate on Windows' part: the prompt runs on a separate, locked screen (the "secure
desktop") that ignores input from every program, so malware cannot click "Yes" for itself. Only real
input devices work there.

**What to do:** answer the prompt with a real mouse, or with the keyboard: the **arrow keys** (or
**Tab**) move between the buttons and **Enter** presses the selected one.

**Why switch2mouse does not work around it:** the only way around it would be to turn off the secure
desktop for these prompts, rebuild switch2mouse as a Windows "UIAccess" accessibility app, and sign it with
your own certificate that Windows is told to trust. Each of those weakens your PC's security (fake
prompts become easier, and anyone who obtained that certificate's key could make programs your PC
trusts), so switch2mouse leaves this protection in place.

### 6.2 A Switch 1 Pro Controller lights up but never connects

Windows sends a new USB device one extra request (the "Microsoft OS descriptor", text string `0xEE`).
The Switch 1 Pro Controller this was tested with never answers it: it goes silent, drops off the USB port
after about 4 seconds and tries again, forever. Windows then never lists the controller, so no program can
see it. It failed the same way on both USB ports that were tried.

**What to do:** tell Windows not to send that request to this model. The value below is the one Windows had
already stored by itself for 8 of the 10 other USB devices on the same PC. Open a terminal **as
administrator**, run this, then plug the controller in again:

```
reg add HKLM\SYSTEM\CurrentControlSet\Control\UsbFlags\057E20090210 /v osvc /t REG_BINARY /d 0000 /f
```

`057E` `2009` `0210` is the vendor, product and revision of that controller. If there is already a key
starting with `057E2009` under `UsbFlags` and it ends differently, use that name instead.

To undo it, run this as administrator:

```
reg delete HKLM\SYSTEM\CurrentControlSet\Control\UsbFlags\057E20090210 /v osvc /f
```

---

## 7. Security and privacy

- **No network code.** switch2mouse uses only these Windows libraries: `kernel32`, `advapi32` (to check
  whether it runs as administrator, for the Start at sign-in entry, and to read which games Windows and Steam
  know), `user32`, `gdi32` (to draw the status label), `shell32`, `winmm`
  (to play the toggle sound), `setupapi`, `hid`, `winusb` and the C runtime. It never connects to the internet or the local network,
  and it never opens a port, so nobody can connect to it.
- **Nothing is stored or sent.** switch2mouse only reads `switch2mouse.ini`; it writes no files and no logs.
  The only registry setting it writes is its own **Start at sign-in** entry (a value named `switch2mouse`
  under your user's `Software\Microsoft\Windows\CurrentVersion\Run` key), and only when you click
  **Start at sign-in**. The installer creates only the Program Files folder, the scheduled task, the
  desktop shortcut and, with `-StartAtLogon`, that entry; the uninstaller removes all of them.
- **Games and anti-cheat.** switch2mouse installs no driver and never opens, reads or changes a game. To notice
  one, it only asks Windows for the front window's type, style, size and process number, whether something is
  running in full-screen Direct3D, and the names of the running programs and which program started which; and it
  reads two records in your user's registry: the games Windows has recognized, and whether Steam says a game is
  running. In mouse mode it sends simulated mouse and keyboard input, which some anti-cheat software may object
  to. In controller mode it sends none, except that it lets go of a button or key that was still held when the
  mode changed. It closes for the anti-cheats it knows ([3.7](#37-games-automatic-controller-mode)). Each game
  sets its own rules, so nobody can promise it is allowed everywhere: **before playing a game with another
  anti-cheat, exit switch2mouse from the tray.**
- **What administrator mode means.** When installed, switch2mouse runs with administrator rights so it can
  click inside admin windows. To keep that safe:
  - the installed `switch2mouse.exe` lives in `C:\Program Files\switch2mouse\`, which only administrators can
    change, so other software running under your account cannot swap it for something else and have the
    task run that with admin rights;
  - the scheduled task can only be created or changed by an administrator;
  - the scheduled task only ever starts that one file; it accepts no commands and nothing can be
    passed into it;
  - `switch2mouse.ini` sits in the same admin-only folder. That matters because a button mapping makes
    switch2mouse type keys with administrator rights; keeping the file admin-only means other software
    cannot quietly remap a button into a harmful key sequence.
- **Not installed?** A copy run straight from the build folder runs with your normal rights and reads
  `switch2mouse.ini` from that folder, so it can do nothing your account could not do already.
- **Read it before you run it.** `switch2mouse.c`, `install.ps1` and `uninstall.ps1` are short and plain;
  you are encouraged to read them before building or installing. The install scripts run PowerShell with
  `-ExecutionPolicy Bypass` for that one run only, because Windows blocks downloaded scripts by default;
  this does not change your system's policy.

---

## 8. How it works

Over USB the Switch 2 Pro Controller sends **no input at all** until it receives an initialization sequence
on its second USB interface (which Windows already drives with its built-in WinUSB driver). switch2mouse:

1. finds the controller (USB vendor `057E`, product `2069`; if there is none, a Switch 1 Pro Controller, product `2009`);
2. opens its WinUSB interface, reads the stick calibration from the controller's memory, sends the
   initialization sequence, sets the player lights, and closes the interface again so other programs can
   use it;
3. reads the controller's input reports (about 250 per second) from its HID interface. It understands
   both the report format it asks for (`0x09`) and the one that SDL-based programs such as the Dolphin
   emulator switch the controller to (`0x05`), and the controller stays in that format after such a
   program closes;
4. in mouse mode, turns stick positions and button presses into mouse movement, wheel, clicks and key
   presses (as mapped in `switch2mouse.ini`) with the Windows `SendInput` function.

switch2mouse checks once a second whether `switch2mouse.ini` has changed, and reloads it if so. Twenty times a
second it looks at the front window to notice games, and once a second it looks through the names of the running
programs for an anti-cheat ([3.7](#37-games-automatic-controller-mode)).

A Switch 1 Pro Controller has no second interface: the handshake, calibration, player lights and input reports
(format `0x30`) all go through its HID interface. It has no C, GL or GR button, so actions set for those do nothing.
It sends only about 75 reports per second, so switch2mouse keeps moving the cursor and scrolling every 4 ms
in between, by the last stick position. That gives about 250 cursor steps per second, as with the Switch 2 one.

If both controllers are plugged in, switch2mouse uses the Switch 2 one.

If no usable input arrives for 1.5 seconds (for example after unplugging, or when another program
switches the controller to a format switch2mouse does not know), switch2mouse starts again from step 1.

When started without administrator rights and the installed task exists, `switch2mouse.exe` asks Windows to
run the task and then exits, so the shortcut always ends up with the administrator copy. The same happens
when Windows starts it at sign-in.

---

## Credits

The USB initialization bytes, the calibration addresses and the input report layout come from SDL's
`src/joystick/hidapi/SDL_hidapi_switch2.c` and `SDL_hidapi_switch.c` (zlib license, code contributed by Valve Corporation).

## License

MIT, see [`LICENSE`](LICENSE).
