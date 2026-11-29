# Gaze

Steer the mouse with your eyes.

Gaze watches the MacBook Pro's webcam, finds your eyes in the picture, and
works out where you are looking on the screen. It then moves the pointer
there.

![The Gaze window showing a tracked face and the gaze indicator](docs/screenshot.png)

## How it works

The webcam gives a picture, not your gaze. Gaze turns that picture into a
direction with three steps:

1. **Find the eyes.** MediaPipe's face landmarker gives 478 points on the
   face, including the centre and rim of each iris.
2. **Measure the look.** For each eye it takes the iris centre relative to
   the two eyelid corners. That gives a horizontal offset (how far the iris
   has rolled left or right) and a vertical one (how far it has rolled up or
   down). The two eyes are averaged, because they should agree.
3. **Learn your mapping.** Raw eye offsets do not correspond to screen
   positions — they depend on your face, your distance from the screen, and
   where the camera sits. So Gaze asks you to look at nine points across the
   screen and fits a line from eye offset to screen position. After that it
   knows where you are looking.

The pointer itself moves through the Wayland virtual pointer protocol, which
Hyprland supports natively. That means no root access, no `uinput`, and no
X server.

## Installing it

As an Arch package, which is how it is meant to be run:

```sh
bin/package       # build the package and install it with pacman
systemctl --user enable --now gaze.service
```

That installs `/usr/bin/gaze`, the worker, the face model, a systemd user
service, and a launcher entry. The service starts the app when you log in
and restarts it if it falls over.

Without root, install it into your own home directory instead:

```sh
bin/install       # installs into ~/.local and enables the service too
```

Either way the app appears in the launcher as **Gaze**.

It can also be started in a particular state:

```sh
gaze --calibrate   # start by calibrating
gaze --steer       # start with the pointer already steering
gaze --paused      # start with the camera closed
```

`--calibrate --steer` together does the whole thing unattended: it
calibrates, then starts steering as soon as the calibration is done.

### Driving the app that is already running

The window must never take the keyboard, or it would swallow the keystrokes
meant for whatever you are working in. Qt will not let a window opt out of
being focused on its own, so the compositor has to do it. Add this to
`~/.config/hypr/hyprland.lua`:

```lua
-- Gaze is a status panel. It must not pull the keyboard away from whatever
-- is being worked in, so it does not take focus when it opens.
o.window("gaze", { no_focus = true })
```

Then `hyprctl reload`.

With that in place, everything is driven through a local socket instead:

```sh
gaze-control calibrate   # start calibrating
gaze-control steer       # start or stop steering
gaze-control pause       # pause, releasing the camera
gaze-control reset       # clear the calibration
gaze-control quit        # quit the app
```

Those make good keybindings, so you can start a calibration or pause the
app without reaching for the mouse:

```bash
bind = $mainMod, C, exec, gaze-control calibrate
bind = $mainMod, P, exec, gaze-control pause
```

## Using it

| Key | What it does |
| --- | --- |
| `C` | Start calibration |
| `Space` | Start or stop steering the pointer |
| `P` | Pause, which lets go of the camera entirely |
| `Esc` | Cancel calibration |
| `?` | Show the shortcuts |
| `Q` | Quit |

**Calibrate first.** Press `C` and look at each circle as it appears. Nine
points across the screen take about twenty seconds. The window shows a live
indicator so you can see the mapping working.

**Steering is a mode, not a default.** The pointer only follows your eyes
while steering is on. Press `Space` to turn it on, and again to hand the
pointer back. That way the app never fights you for the cursor.

**Pause lets go of the camera.** Press `P` and the app stops looking, closes
the camera, and frees the device for anything else that wants it. Nothing
is recorded and no frames are processed while it is paused. Press `P` again
to pick up where you were, steering included.

## Accuracy

A laptop webcam cannot see the pupil directly, so Gaze estimates gaze from
the position of the iris within the eye opening. That gives a usable
direction but not a pixel-precise one — expect the pointer to land within a
few percent of the screen from where you are really looking. It is good
enough for coarse pointing, for selecting a region, or for keeping a window
in view. It is not good enough to hit a small button without checking first.

Two things help:

- **Calibrate in the position you will use.** The mapping depends on where
  you are sitting.
- **Face the screen.** Turning your head changes the reading. The app
  compensates for head rotation, but a face straight to the camera is
  always better.

Bright light helps a lot. The app lifts the contrast of dim frames
automatically, but a well-lit face is measurably more accurate.

**The calibration has to be done properly.** Watch each circle as it
appears. If you look at the screen the whole time instead, the app cannot
tell where you were looking, and it will say so rather than steering the
pointer the wrong way.

## Layout

```text
bin/build             qmake6 and make
bin/install           install into ~/.local, no root needed
bin/package           build an Arch package and install it with pacman
bin/test              run the C++ tests
pkgbuild/PKGBUILD     the recipe for omarchy-pkgs
pkgbuild/gaze.service the systemd user service
src/main.cpp          app setup, hands the backend and theme to QML
src/backend.{h,cpp}   the app's state: the worker, calibration, the pointer
src/theme.{h,cpp}     follows the live Omarchy theme
src/wayland-pointer.* absolute pointer control over the virtual pointer protocol
src/Main.qml          the window
src/CalibrationOverlay.qml  the full-screen target shown while calibrating
worker/gaze_worker.py the vision worker: webcam to eye offsets to screen
tests/                unit tests for the geometry, the calibration, and the theme
```

The vision runs in a separate Python process. The C++ side owns the window
and the pointer; the worker owns the camera and the maths. They talk over
newline-delimited JSON on stdin and stdout.

## Tests

```sh
bin/test                    # the C++ tests
python3 tests/test_gaze.py  # the geometry and calibration tests
```

## Requirements

- Omarchy on Wayland (Hyprland)
- A camera at `/dev/video1`
- `qmake6`, `make`, and a C++ compiler
- Python 3 with `mediapipe`, `opencv-python-headless`, and `numpy`
- The `no_focus` window rule above, so the panel does not steal the keyboard

The package builds its own environment for MediaPipe, since there is no
Arch package for it. numpy and OpenCV come from the Arch repositories and
are reused rather than downloaded again.

## Publishing

The recipe in `pkgbuild/` follows the omarchy-pkgs layout: a `PKGBUILD` and
`.omarchy/package.json` with `source: local`, `auto_merge`, and an
`upstream.watch` on the GitHub repository, so a new release syncs itself.

To ship it, tag `v<version>` and make a GitHub release, then add the
package to `omacom/omarchy-pkgs` under `pkgbuilds/gaze/`.

## Licence

MIT.
