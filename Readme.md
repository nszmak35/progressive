# Progressive

**Your desktop is a universe.**

Progressive is a Wayland compositor for Linux built on [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) 0.20 and [SceneFX](https://github.com/wlrfx/scenefx) 0.5. It has exactly one layout, **ORBITAL**: windows are planets, stars and satellites that orbit each other, fly with inertia and collide according to a simple physical model. There are no tiles and no floating/tiling modes; windows are grouped into tags (workspaces), each with its own universe.

It is a separate project, written from scratch around its own layout, and it reuses proven wlroots/SceneFX integration code from the Solux compositor (see *Licenses*).

## Features

- **ORBITAL layout** in two views: 2D *Space* (infinite canvas, top-down) and 3D *Orbital* (free perspective camera). Both are the same world; switching is an animated camera move.
- **Planets, satellites, stars, moons.** The first window is a planet; the next windows become its satellites while the camera stays on it. Satellites orbit at a constant, configurable speed on visible, thin orbit rings and never overlap.
- **Real inertia.** Drag a satellite away and it leaves its orbit; let go and it glides on, slowing down. Mass follows window size; collisions have impulse, restitution, drag and decay.
- **Collisions break systems.** When two planets or stars collide, both orbit systems disappear, all satellites are released and scatter. Direction and speed depend on the strength and direction of the impact. Windows keep their size.
- **SceneFX effects:** rounded corners, shadows, blur, star glow, multi-layer borders (base, start and end rings).
- **Animations are always on:** window open/close, orbit fade, camera flights, 2D/3D switch, collision shockwave and pulse. Every duration and curve is configurable.
- **Tags (workspaces):** `tags = n` tags per monitor, each with its own windows, orbits, zoom, camera position and mode (Space / Orbital). Switching animates (slide, fade or zoom, see `Animations`; a slide can be cut to the screen); `ext-workspace-v1` and foreign-toplevel management are tag aware, so panels show and switch tags.
- **Wallpaper** (`rootimage`) that follows the camera: it magnifies with the zoom, shifts with the view (parallax) and with the rotation in Orbital mode, and cross-fades when it changes. A switch between 2D and 3D (`mode`) plays a short zoom-and-tilt animation of the wallpaper (it follows `animation_duration_mode` and `animation_curve_mode`). If you prefer a plain background picture, `rootimage_animations = False` makes it fully static, including during that switch. Background stars can be switched off (`stars = False`) and fade in and out, and `rootimage_stars_visible = True` draws them on top of the wallpaper.
- **Python configuration** in `~/.config/progressive/config.py`, including every key binding.
- **Own IPC protocol (PIPC/1)** and the `progressivectl` utility.
- **XWayland**, **foreign-toplevel management** (taskbars/docks), layer-shell, session lock, idle inhibit, output management and power management, pointer constraints, gestures, virtual keyboard/pointer, XDG decoration, cursor shape.
- **Frugal:** when nothing moves, no frames are rendered and the process sleeps. The physics core is plain C and does no allocation while simulating.

## Performance optimizations

The orbital simulation and rendering hot paths are tuned for low CPU usage:

- **Physics:** the root-body list is preallocated on the `Universe` instead of being allocated on every collision substep; the broad-phase collision check compares squared distances and avoids `sqrt`/`hypot` for non-colliding pairs; `sin`/`cos` of the orbital inclination are cached when parameters change; angle wrapping uses `floor` instead of `fmod`.
- **Orbit rings (CPU path):** two pooled textures are ping-ponged instead of allocating a new buffer on every update; only previously painted dirty rectangles are cleared; rasterization uses float math and cheaper key hashing.
- **Stars:** vertical wrapping uses `floor` and scene nodes are moved only when the quantized star position actually changes.
- **Scene updates:** unchanged source boxes, positions, destination sizes, corner radii and client layout work are skipped before calling SceneFX.
- **Fullscreen:** while an opaque fullscreen window covers a monitor, orbital world updates and rendering are paused and resume when it is closed.

The physics changes keep simulation results identical: a deterministic 12/30/60-body microbenchmark (600 frames) runs 1.7–1.8× faster in the orbit core with matching state hashes.

## Requirements

You need these to build Progressive:

- a C11 compiler (gcc or clang), `make`, `pkg-config`
- wlroots **0.20** and SceneFX **0.5** (headers and libraries)
- wayland (with `wayland-scanner`), wayland-protocols, xkbcommon, libinput, pixman, libdrm
- Python 3 with the development headers (the config file is embedded Python)
- libx11, xcb and xcb-icccm, only if you want XWayland support

At runtime you also want `xorg-xwayland` if you use X11 apps.

## Installing the dependencies

The easy part first. Everything except wlroots and SceneFX is in every distro's repositories.

**Arch / Manjaro**

```sh
sudo pacman -S --needed base-devel pkgconf wayland wayland-protocols \
    libxkbcommon libinput pixman libdrm python libx11 libxcb xcb-util-wm xorg-xwayland
```

**Debian / Ubuntu**

```sh
sudo apt install build-essential pkg-config libwayland-dev \
    libwayland-bin wayland-protocols libxkbcommon-dev libinput-dev libpixman-1-dev \
    libdrm-dev python3-dev libx11-dev libxcb1-dev libxcb-icccm4-dev xwayland
```

**Void Linux**

```sh
sudo xbps-install -S base-devel pkg-config wayland-devel \
    wayland-protocols libxkbcommon-devel libinput-devel pixman-devel libdrm-devel \
    python3-devel libX11-devel libxcb-devel xcb-util-wm-devel xorg-server-xwayland
```

Package names can differ a bit on other distros, so if `make` complains about a missing `.pc` file, search your package manager for that name plus `-dev` or `-devel`.

### wlroots 0.20 and SceneFX 0.5

Both are required and have to match (SceneFX 0.5 is built against the wlroots 0.20 ABI). Install them from your distro if it ships these versions, otherwise get them here:

- wlroots: https://gitlab.freedesktop.org/wlroots/wlroots
- SceneFX: https://github.com/wlrfx/scenefx

## Build and install

```sh
make                 # builds ./progressive and ./progressivectl
sudo make install    # installs to /usr/local, the default config to /etc/progressive/
sudo make uninstall
make clean
```

Variables such as `PREFIX`, `SYSCONFDIR`, `DESTDIR` and `CC` can be set on the command line or in `config.mk`. To build without XWayland comment out `XWAYLAND` and `XLIBS` in `config.mk` (then you do not need xcb either).

After `sudo make install` copy the default config to your home directory and edit it from there:

```sh
mkdir -p ~/.config/progressive
cp /etc/progressive/config.py ~/.config/progressive/config.py
```

## Running

From a TTY: `dbus-run-session progressive` (or pick *Progressive* in your display manager; `make install` adds the session entry). Inside another Wayland compositor it starts as a nested window.

```
progressive [-s startup-command] [-c config.py] [-d] [-v]
  -s   run a command at startup; the compositor exits when it exits
  -c   use this file instead of ~/.config/progressive/config.py
  -d   debug logging
  -v   print the version
```

## How ORBITAL works

| Situation | Result |
|---|---|
| First window | Becomes the central **planet**; the camera flies to it. |
| New window while the camera is on a planet | Becomes its **satellite** and joins the orbit ring. |
| New window while the camera is free | Joins the system whose orbit area is visible on screen (the one nearest to the centre). If no orbit is in view, it becomes a **new planet** at a free spot in view. |
| `SUPER+A` on a satellite | It leaves its parent and becomes an independent planet (shockwave and pulse). It keeps its own satellites. |
| `SUPER+SHIFT+P` on a satellite | **Planetary swap:** it takes the place of its centre; the old centre (with the other satellites) orbits it. In a star system a planet takes the star's place, a moon takes its planet's place. |
| `SUPER+SHIFT+J` / `SUPER+SHIFT+K` | **Planet stack:** like the swap above, but every press moves the planet one step further around the system (next / previous window), so every window of the system takes a turn as the planet. Focus follows the new planet. |
| `SUPER+SHIFT+P` on a planet/star | The newest window takes the centre and the old centre becomes its satellite on the orbit. Press again and everything goes back. |
| `SUPER+O` on a planet | Becomes a **star**: every satellite gets its own orbit, slower the further out (Kepler-like). Press again to go back. |
| `SUPER+ALT`+left button, drag (**move2**) | Moves the window like a normal drag, but it also **joins and gathers systems**. (1) When the dragged window touches the orbit of another planet or star, it becomes a satellite of it; its own satellites are released, keep their orbital motion and are drawn to the orbits of that system; each joins the moment it touches an orbit (not through an impact): on the shared orbit of a planet, or each on its own orbit around a star. (2) Every independent window that touches an orbit of the dragged window is pulled in and becomes its satellite, bringing its own satellites along; a window without satellites pulls in a window that you bring close to it. Take a window out again (drag it, or `SUPER+A`) and the satellites it brought along that are still in the same system come back to it. While move2 is held the window passes through other bodies without colliding. |
| Drag a satellite (`SUPER`+left button) | Leaves the orbit, follows the pointer, and keeps flying when released. |
| Two planets/stars collide | Both systems dissolve; satellites scatter away from the impact. |
| `SUPER+A` on a planet/star with satellites | Its orbit system **dissolves**: every satellite (at any depth) flies on along its former orbit (inertia) with a mild push away from the centre, like a weak collision, with a shockwave and a pulse. |
| Close a planet that has satellites | The largest satellite takes its place and keeps the system together. |
| `SUPER+SHIFT+S` | Switch between 2D *Space* and 3D *Orbital*. |

Planets keep all satellites on **one shared orbit** (evenly spaced, radius chosen so nothing overlaps). Stars give **each satellite its own orbit**. Systems nest: a satellite can have moons, a moon can be turned into a planet, and so on.

Dialogs, menus and windows matching a `float` rule are not part of the orbital system (they do not orbit or collide), but they live on the canvas: they stay centred over their parent (or over the window that had the focus before them) and use its scale, so they zoom and move together with it. Menus and tooltips of X11 windows follow their window the same way. Fullscreen windows cover the output and rejoin their orbit afterwards.

## Configuration

The file is Python and is executed on top of the defaults. The system default is `/etc/progressive/config.py`; your file is `~/.config/progressive/config.py` (or `$XDG_CONFIG_HOME/progressive/config.py`). Your file starts with a copy of the defaults, so you can change single values or replace whole tables:

```python
Orbital.orbit_speed = 30                       # tweak one value
Orbital.orbit_color = "#ffcc66"
keys.append(["MODKEY", "b", "spawn", "firefox"])   # add a binding
```

Start from the complete, commented default: `cp /etc/progressive/config.py ~/.config/progressive/config.py`.

The configuration reloads by itself: the compositor watches the config file (and the default one in `/etc/progressive`) and reloads it shortly after it is saved, no key press or command needed. A reload applies live: colours, the wallpaper switches (`rootimage_animations`, `rootimage_stars_visible`), corner radius, borders, shadows, blur, opacity, animations, orbit and physics settings, stars, key bindings, mouse bindings, gestures, keyboard layout and options, libinput settings and output rules (scale, transform, position). Decorations of already open windows are rebuilt as if the windows were new. Not re-run on reload: `autostart`, `start_mode`; `window_width`/`window_height` and `rules` apply to windows opened afterwards. A file with a Python error is rejected with a message and the running configuration stays active. Unknown setting names are reported as warnings.

Colors: `"0xRRGGBBAA"`, `"#RRGGBBAA"`, `"#RRGGBB"` or `[r, g, b, a]` floats. Durations are milliseconds. Curves are CSS-style cubic bezier strings `"x1, y1, x2, y2"`.

### `class Orbital`

| Setting | Default | Meaning |
|---|---|---|
| `orbit_gap` | 36 | Free space between neighbouring bodies on an orbit. |
| `orbit_speed` | 14.0 | Satellite rotation in degrees per second. Negative reverses the direction; `0` stops rotation. |
| `star_kepler` | 1.0 | Stars: orbit *k* rotates at `orbit_speed * (R1 / Rk) ^ star_kepler`. |
| `inclination` | 0.0 | Tilt of the orbit planes in degrees (visible in 3D). |
| `orbit_settle_rate` | 5.0 | How fast radii, spacing and speeds ease after a change. |
| `window_width`, `window_height` | 900, 580 | Size requested for new windows. |
| `orbit_visible` | True | Draw orbit rings. |
| `orbit_color` | `0x9db4ffff` | Orbit colour. |
| `orbit_opacity` | 0.5 | Orbit line opacity. |
| `orbit_thickness` | 1.0 | Orbit line width in pixels. |
| `orbit_glow`, `orbit_glow_width`, `orbit_glow_opacity` | True, 5.0, 0.12 | Soft glow around the orbit lines. |
| `mass_scale` | 1.0 | Mass = window area in megapixels × this value. |
| `collision_scale` | 1.12 | Radius of the circle used for orbit spacing and for touching an orbit = ½·√(width·height) × this value. The body of a window in collisions is the window itself: its exact rectangle. |
| `drag` | 1.7 | Resistance (1/s). Higher values stop windows sooner. |
| `stop_speed` | 40 | Below this speed (px/s) windows brake harder and come to rest. |
| `restitution` | 0.82 | Bounciness of collisions, 0 to 1. |
| `max_speed` | 7000 | Speed limit in px/s. |
| `collision_min_speed` | 25 | Gentler contacts are resolved without breaking systems. |
| `scatter`, `scatter_min` | 0.9, 260 | How violently satellites fly apart: gain and minimum speed. |
| `fling_gain`, `fling_sample_ms` | 1.0, 90 | Throw speed multiplier and the time window used to measure it. |
| `impact_effects`, `impact_color`, `pulse_strength` | True, `0xdbe6ffff`, 0.045 | Shockwave and window pulse on collisions and on every detach (`SUPER+A`). The wave stays attached to the point of impact in the world (it follows the camera), slows down and thins out as it spreads, and a fainter echo ring follows it. |
| `star_glow`, `star_glow_color`, `star_glow_sigma` | True, `0xffc866a0`, 60 | Glow of stars. |
| `starfield`, `star_count`, `star_color`, `star_parallax` | True, 140, `0xffffffff`, 1.0 | Background stars with parallax. `starfield` switches them on/off and `star_color` is their colour; both fade smoothly after a reload (see `animation_duration_color`). |
| `start_mode` | `"space"` | `"space"` (2D) or `"orbital"` (3D) at startup. |
| `zoom_min`, `zoom_max`, `zoom_step` | 0.08, 3.0, 1.15 | Zoom limits and factor per step. |
| `camera_distance` | 1400 | Eye distance; larger means weaker perspective. |
| `orbital_pitch`, `orbital_yaw` | 38, 22 | Default 3D view angles in degrees. |
| `fly_step`, `rotate_step` | 160, 6 | Distance and angle of one fly/rotate key press. |
| `follow_new_windows` | True | New windows join the system the camera is on. |
| `focus_fit`, `focus_fit_ratio` | True, 0.8 | Zoom so that the whole focused system fits the screen. |
| `pan_inertia`, `pan_friction` | True, 3.5 | The canvas (or the 3D view) keeps gliding after a drag; higher friction stops sooner. |

### Other classes

- Corner radius `0` means square corners everywhere: windows, all three border rings, shadow and blur.
- `Appearance`: `sloppyfocus`, `rootcolor` (fades smoothly to a new value after a reload, see `animation_duration_color` / `animation_curve_color`; the stars are set in `Orbital`: `starfield` and `star_color`), `rootimage` (wallpaper path, `~/` is your home directory, `""` = none; JPEG, PNG, BMP or GIF; it fades in on reload; a missing, unreadable or damaged file is **not applied** and the old wallpaper stays), `rootimage_zoom` (magnification at `zoom_max` compared to `zoom_min`, 1 = the wallpaper never zooms), `rootimage_pan` (how much of the camera movement the wallpaper follows, 0 = fixed), `rootimage_animations` (`True`/`False`, default `True`: `True` = the wallpaper moves with the camera, i.e. zoom and parallax; `False` = a static picture that never zooms or shifts; a new wallpaper still fades in), `rootimage_stars_visible` (`True`/`False`, default `False`: `False` = the wallpaper covers the background stars, `True` = the stars are drawn over it; it only has an effect while `starfield = True`), `scenefx_opacity_active/inactive`, `scenefx_shadow*`, `scenefx_corner_radius`, `fullscreen_bg`, `bypass_surface_visibility`.
- `Tags`: `tags = n` (top level or in `class Tags`), 1 to 32 tags per monitor (default 9). Every tag has its own universe, zoom, camera position and mode. Windows of a tag that is not shown are not simulated and are suspended. When you lower the number, windows of removed tags move to the last tag.
- `Blur`: `blur`, `blur_xray`, `blur_radius`, `blur_num_passes`, `blur_noise`, `blur_brightness`, `blur_contrast`, `blur_saturation`.
- `Border_Details`: `borderpx`, `borderspx`, `borderepx`, `borderspx_offset`, `borderepx_negative_offset`, `border_color_type` (`BrdOriginal`, `BrdStart`, `BrdEnd`, `BrdStartEnd`) and all focus/urgent/normal colours.
- `Animations`: `animation_type_open/close` (`zoom`, `fade`, `none`), `zoom_initial_ratio`, `fadein_begin_opacity`, `fadeout_begin_opacity`, `animation_duration_*` (`open`, `close`, `focus`, `camera`, `mode`, `zoom`, `impact`, `orbit`, `fly` for one fly/rotate key press, `color` for rootcolor/star_color/starfield/rootimage after a reload, `tag` for a tag switch) and `animation_curve_*` (`open`, `close`, `focus`, `camera`, `mode`, `impact`, `opafadein`, `opafadeout`, `color`, `tag`). Tag switch: `animation_type_tag` is `slide` (the whole view slides; `tag_slide_distance` in monitor widths, `tag_slide_fadeout` = opacity the leaving windows end with), `fade`, `zoom` or `none`. `tag_slide_fullview` (`True`/`False`, default `False`, slide only): `False` cuts each tag to its own screen while it slides, so a window or an orbit that sticks out of the screen never covers the tag you are switching to (the cut part of a window loses its rounded corners and shadow while the slide runs); `True` slides everything whole, including the part that is off screen. `tag_animation_only_open` (`True`/`False`, default `True`, `zoom` and `fade` only): `True` = only the windows of the new tag play the open animation (`animation_type_open`, for `fade` a plain fade-in) and the old ones vanish at once; `False` = the old windows also play the close animation (`animation_type_close`, for `fade` a plain fade-out). Both options apply on reload. Values outside a sensible range (negative durations, unknown animation types, `zoom_step` <= 1, ...) are reported at load/reload and corrected instead of being used.
- `Input`: `modkey` (`"super"` or `"alt"`), `keyboard_layout`, `keyboard_options`, `repeat_rate`, `repeat_delay`, libinput options (`tap_to_click`, `natural_scrolling`, `accel_profile`, ...), `swipe_min_threshold`.

### Tables

```python
autostart = ["waybar"]                                  # started with the compositor
rules     = [{"appid": "pavucontrol", "role": "float"}]  # appid/title are glob patterns
monrules  = [["eDP-1", 1.5, "WL_OUTPUT_TRANSFORM_NORMAL", 0, 0]]
keys      = [["MODKEY|SHIFT", "s", "togglemode", None]]  # [modifiers, keysym, action, argument]
buttons   = [["ClkClient", "MODKEY", "BTN_LEFT", "moveresize", "move"]]
gestures  = [["SWIPE", "left", 3, "focusnext", None]]    # [kind, ...]; see "Touchpad gestures" below
```

Rule keys: `appid`, `title`, `role` (`auto`, `planet`, `star`, `satellite`, `float`), `fullscreen`, `monitor`, `tag` (1..`tags`: the window opens on that tag), `width`, `height`.
Modifiers: `MODKEY`, `SUPER`, `ALT`, `CTRL`, `SHIFT`, combined with `|`. Key names are xkb keysym names.
Mouse: click targets `ClkClient` / `ClkRoot`; buttons `BTN_LEFT`, `BTN_RIGHT`, `BTN_MIDDLE`, `SCROLL_UP`, `SCROLL_DOWN`; button actions `moveresize` (`move`/`resize`), `move2`, `camerapan` (also written `canvasdrag`) and every normal action.

Touchpad gestures (all rows are in `gestures`, reload with the file; every row ends with `action, argument` and may use any action):

| Kind | Row | What it does |
|---|---|---|
| `SWIPE` | `["SWIPE", "left\|right\|up\|down", fingers, action, arg]` | One action when the swipe is over. |
| `TRAVEL` | `["TRAVEL", "MODS", fingers, action, arg]` | While `MODS` are held (`MODKEY`, `SUPER`, `ALT`, `CTRL`, `SHIFT` joined with `\|`, or `NONE`) and `fingers` (3 or more) move on the touchpad, the touchpad acts like a mouse with a held button: the drag actions `canvasdrag` (same as `camerapan`), `moveresize` (`move` / `resize` / `move2`) and `move2` get the movement of the fingers instead of the mouse; any other action runs once when the fingers go down. A TRAVEL row takes its fingers away from `SWIPE` and from the client. |
| `TZOOM` | `["TZOOM", "ZoomRoot\|ZoomClient", "in\|out", fingers, action, arg]` | Pinch with the pointer over empty space (`ZoomRoot`) or over a window (`ZoomClient`); `in` = the fingers come together, `out` = they spread. `zoomin` / `zoomout` follow the fingers continuously, any other action runs once per `zoom_step` of pinching. A pinch with no matching TZOOM row goes to the window as before. |
| `TROTATE` | `["TROTATE", "RotateRoot\|RotateClient", "left\|right", fingers, action, arg]` | Twisting two fingers (`left` = counterclockwise). `rotateleft` / `rotateright` turn the camera continuously (3D view), any other action runs once per 20 degrees. |
| `PINCH` | `["PINCH", "in\|out", fingers, action, arg]` | One action when a pinch is over (the old kind). |

The old settings `starscolor`, `stars` (Appearance) and `pinch_zoom` (Orbital) are gone: use `star_color` and `starfield` in `Orbital`, and `TZOOM` rows in `gestures` (the default config has them). The loader reports the old names as unknown settings.


### Actions

`spawn <command>` · `killclient` · `quit` · `togglemode` · `mode <space|orbital|toggle>` · `detach` · `togglestar` · `toggleplanetary` · `planetstack <1|-1>` · `focusnext` · `focusprev` · `focusparent` · `focuschild` · `cameracenter` · `cameraoverview` · `camerareset` · `zoomin` · `zoomout` · `flyforward` / `flyback` / `flyleft` / `flyright` / `flyup` / `flydown` · `rotateleft` / `rotateright` / `rotateup` / `rotatedown` · `toggleorbits` · `orbitspeed <±degrees>` · `togglefullscreen` · `focusmon <±1>` · `sendmon <±1>` · `kblayout` · `chvt <n>` · `view <tag>` · `tag <tag>` (move the focused window) · `cycletag <±1>`

The default config binds `chvt` (CTRL+ALT+F1..F12), `view` (SUPER+1..9) and `tag` (SUPER+SHIFT+1..9) with `for` loops; `config.py` is plain Python, so loops work in your own file as well.

### Default bindings (`MODKEY` = Super)

| Keys | Action |
|---|---|
| `SUPER+SHIFT+S` | Toggle 2D / 3D |
| `SUPER+A` | Satellite becomes an independent planet |
| `SUPER+O` | Planet ⇄ star (individual orbits) |
| `SUPER+SHIFT+P` | Planetary swap with the centre (press again to undo) |
| `SUPER+SHIFT+J`, `SUPER+SHIFT+K` | Planet stack: next / previous window becomes the planet |
| `SUPER+Return`, `SUPER+D` | `foot`, `wmenu-run` |
| `SUPER+Q`, `SUPER+SHIFT+Q` | Close window, quit |
| `SUPER+Tab`, `SUPER+SHIFT+Tab` | Next / previous window (camera flies there) |
| `SUPER+Up`, `SUPER+Down` | Parent / first child in the hierarchy |
| `SUPER+C`, `SUPER+0` | Centre on the focused system, reset zoom |
| `` SUPER+` `` | Overview: zoom out to see every system; press again to fly back |
| Left click on a window of another system | Camera flies to that system |
| `SUPER+=`, `SUPER+-` or `SUPER`+wheel | Zoom |
| `SUPER+W/S/J/L`, `SUPER+CTRL+W/S` for up/down | Fly the camera |
| `SUPER+ALT+arrows` | Rotate the 3D camera |
| `SUPER+P`, `SUPER+[`, `SUPER+]` | Show/hide orbits, slow down / speed up satellites |
| `SUPER`+left drag / right drag | Move (and throw) / resize a window |
| Left drag on empty space | Pan (2D) or rotate (3D) |

## IPC and `progressivectl`

`progressivectl` talks to the compositor over **PIPC/1**, a line-based protocol on a Unix socket (`$PROGRESSIVE_SOCKET`, by default `$XDG_RUNTIME_DIR/progressive-$WAYLAND_DISPLAY.sock`, permissions 0600, peer uid checked).

```
progressivectl ping | state | list
progressivectl mode [space|orbital|toggle]
progressivectl focus <id|next|prev|parent|child>
progressivectl detach [id] | star [id] | planetary [id] | planetstack <1|-1> | kill [id]
progressivectl camera center|reset|zoom-in|zoom-out
progressivectl camera fly <forward|back|left|right|up|down>
progressivectl camera rotate <left|right|up|down>
progressivectl orbits <show|hide|toggle>
progressivectl speed <degrees-per-second>
progressivectl kblayout                     # alias: set-kblayout
progressivectl set-tag <n|next|prev>        # show a tag on the current monitor
progressivectl sendtag <n> [id]             # move a window to a tag
progressivectl set-rootimage <path|none>    # wallpaper until the next config reload; none = the configured one
progressivectl rootimage                    # the wallpaper that is shown
progressivectl watch [topics...] [get-<key>...]
progressivectl watch-focus | watch-mode | watch-kblayout | watch-impact | watch-window | watch-monitor | watch-rootimage | watch-all
progressivectl watch-tag [n] [get-<key>...]  # all tags, or only tag n
progressivectl quit
progressivectl raw <line>
```

### Watching events

`watch-*` prints the **current state at once** and then every change, so a status bar does not have to wait for something to happen. By default every event is one JSON line:

```
$ progressivectl watch-focus
{"event":"focus","window":{"id":3,"appid":"foot","title":"~","monitor":"eDP-1","role":"satellite","parent":1,"x":120.0,"y":0.0,"z":-340.5,"width":900,"height":580,"focused":true,"fullscreen":false}}
```

Add one or more `get-<key>` arguments to get plain text instead: only the requested values, one line per event, separated by tabs, with no JSON. The line is empty when the value is `null` or missing (for example when no window is focused), so a bar can clear itself.

```
progressivectl watch-focus get-appid          # foot
progressivectl watch-focus get-title          # ~
progressivectl watch-focus get-appid get-title
progressivectl watch-mode get-mode            # space / orbital
progressivectl watch-kblayout get-name        # English (US)
```

| Topic | Events | Keys for `get-` | State sent at once |
|---|---|---|---|
| `focus` | the focused window changed | `id appid title monitor role parent x y z width height focused fullscreen` | the focused window (`null` if none) |
| `mode` | 2D/3D switched | `mode monitor` | every monitor |
| `kblayout` | layout changed | `name` | the active layout |
| `monitor` | output added or changed | `name x y width height mode` | every monitor |
| `window` | `kind` is `open` or `close` | `kind` and the window keys | every open window with `kind` `existing` |
| `tag` | a tag was shown or hidden, got or lost windows, wants attention | `monitor tag tags active urgent windows mode zoom` and the keys of the focused window of that tag (`appid title ...`) | every tag of every monitor |
| `rootimage` | the wallpaper changed (`source` is `config`, `ipc` or `none`) | `path source active` | the current wallpaper |
| `impact` | two planets collided | `a b speed freed` | nothing (no state) |

```
progressivectl watch-tag 3 get-active          # true / false whenever tag 3 is shown / hidden
progressivectl watch-tag get-tag get-active get-windows
```

Waybar example: `"exec": "progressivectl watch-focus get-title"` shows the focused window title; use `"escape": true` so that titles with `&` or `<` do not break the markup. A module can combine topics: `progressivectl watch focus mode get-title`.

### Protocol

One request per line (`<command> [arguments]`); one JSON object per response, `{"ok":true,...}` or `{"ok":false,"error":"..."}`. After `watch <topics>` the server answers `{"ok":true,"watching":true}`, sends the current state of the topics, and then pushes one JSON event per line. The `get-<key>` handling is done by `progressivectl`; the protocol itself always carries full JSON. The compositor never blocks on a client: a connection that cannot keep up is dropped.

### Wayland protocol

The compositor also exposes the global `zprogressive_ipc_v1` (it shows up in `wl_registry`, for example in wayfetch), described in `protocols/progressive-ipc-unstable-v1.xml` and installed to `$(DATADIR)/progressive/protocols/`. A status bar can bind it without the socket: after binding it receives `keyboard_layouts`, `keyboard_layout`, `mode` (once per output), `focus` and `rootimage`, each again when it changes, and `window` / `impact` as they happen. Requests: `set_keyboard_layout(index)` and `action(name, argument, output)`, which runs an action of the `keys` list (`spawn`, `quit` and the pointer actions are not available through it). The protocol is experimental (`unstable`).

## Screen sharing and OBS (PipeWire)

Screen capture works through `xdg-desktop-portal` and `xdg-desktop-portal-wlr` (wlr-screencopy and export-dmabuf are provided by Progressive) and PipeWire. Install `xdg-desktop-portal`, `xdg-desktop-portal-wlr`, `pipewire` and `wireplumber`, and start the session with `dbus-run-session progressive` (the installed session entry does this). Progressive then exports `DISPLAY`, `WAYLAND_DISPLAY`, `XDG_CURRENT_DESKTOP` and `XDG_SESSION_TYPE` to the D-Bus and systemd user environments, which is what lets the portal see the session. `XDG_CURRENT_DESKTOP` is `progressive:wlroots`, so the portal backend for wlroots compositors is selected automatically. It is given only to the D-Bus and systemd environments and to the `autostart` and startup commands, not to programs started later, so tools like fastfetch show no desktop environment. In OBS add a *Screen Capture (PipeWire)* source. If you keep your own `~/.config/xdg-desktop-portal/progressive-portals.conf`, it can look like this:

```ini
[preferred]
default=wlr;gtk
```

## Layout of the source

```
src/progressive.c     compositor core: clients, focus, actions, IPC glue, setup, main
src/core/             physics, orbit layout, camera (no Wayland dependency)
src/config/           Python configuration loader
src/orbital/          scene-graph glue: projection, orbit rings, effects, drag and throw
src/orbital/tags.h    tags: universe and view per tag, switching, animation
src/ext_workspace/    ext-workspace-v1 (tags as workspaces)
src/effects/          borders, shadows, blur, wallpaper (image_load.c decodes with stb_image)
src/shell/ xwayland.h layer-shell, session lock, foreign toplevel, XWayland
src/input/ src/output/ keyboard, pointer, gestures; monitors
src/ipc/              PIPC/1 server, the shared protocol header, the Wayland global (wl_ipc.h)
protocols/            protocol XML (layer-shell, output-power, ext-workspace, progressive-ipc)
src/progressivectl/   the control utility
default/config.py     the default configuration
```

## Known limitations

- Windows are scaled by resizing their buffers on screen (zoom and perspective), so text is slightly soft at scales other than 1. Popups, menus and tooltips are scaled together with their window.
- Orbit rings in the 3D view are rasterised on the CPU into a texture that covers only the visible part of the screen; it is only redone when the view changes. The near side of a ring is drawn brighter than the far side.
- Each monitor is its own universe. Windows move between monitors with `sendmon` (`SUPER+SHIFT+,` / `SUPER+SHIFT+.`), not by dragging across the edge.

## Licenses

GNU GPL v3, see `LICENSE`. Progressive builds on the dwl lineage and on the Solux compositor; the licenses of dwl, dwm, sway, tinywl and mangowm are in `licenses/`.
