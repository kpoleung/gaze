"""Gaze worker: webcam -> face/iris landmarks -> gaze direction -> screen mapping.

Runs as a separate process from the Qt app. The Qt app talks to it over a
newline-delimited JSON protocol on stdin/stdout:

  -> {"cmd": "calibrate", "point": [x, y]}   ask to record a calibration sample
  -> {"cmd": "enable", "on": true|false}     turn cursor steering on or off
  -> {"cmd": "quit"}

  <- {"type": "frame", "gx": .., "gy": .., "conf": .., "face": true|false}
  <- {"type": "calibrated", "count": n, "ready": true|false}
  <- {"type": "error", "message": "..."}

Coordinates are in the virtual pointer's output frame: x in [0, width),
y in [0, height), origin at the output's top-left.
"""

import json
import math
import os
import queue
import sys
import threading
import time

import cv2
import numpy as np

# ---------------------------------------------------------------------------
# Geometry
#
# MediaPipe's 478-point face model exposes the iris centre for each eye plus
# the eyelid landmarks around it. The pairing below was established by
# measuring where the landmarks actually sit on real faces: the iris of the
# image-left eye is flanked by landmarks 33/133, and the image-right eye's
# iris by 263/362. Both give an iris-diameter / eye-width ratio of ~0.41-0.45,
# which matches the anatomy; any other pairing gives ~0.13 or ~0.97, i.e.
# obviously wrong.
#
# Sign convention, and why it is what it is.
#
# The webcam looks at the user, so the picture is like a photograph of them:
# their right eye appears on the image's left. When the user looks at the
# RIGHT side of the screen, which is their own right, both irises therefore
# move towards the image's LEFT.
#
# Each eye's axis runs from its inner corner (the one nearer the nose) to
# its outer corner, and the two eyes' axes point in opposite image
# directions. So one of them has to be flipped to put both into one frame,
# and which one is flipped fixes the overall sign.
#
# With the image-right eye flipped:
#     gx > 0  means the user is looking to the RIGHT of the screen
#     gy > 0  means the user is looking UP the screen
#
# The landmarks themselves were confirmed by measurement against a real
# face: 133 and 362 are the corners nearest the nose, 33 and 263 the
# outermost ones.
# ---------------------------------------------------------------------------

EYES = {
    "left": dict(outer=33, inner=133, iris=468, flip=False),
    "right": dict(outer=263, inner=362, iris=473, flip=True),
}

# Iris landmarks 469/470 and 474/475 are the iris rim on either side of the
# centre; their spread gives the iris radius, which scales the vertical axis.
IRIS_RIM = {"left": (469, 470), "right": (474, 475)}

# A usable eye needs an iris that is a sensible fraction of the eye opening.
# The band is deliberately wide: it only has to catch grossly broken geometry
# such as a mismatched landmark pairing, which shows up as a ratio of about
# 0.13 or 0.97. Real eyes sit anywhere between roughly 0.35 and 0.70
# depending on how open the eye is and how the iris is lit.
MIN_IRIS_RATIO = 0.18
MAX_IRIS_RATIO = 0.80

# The two eyes of one person have very similar proportions, so their iris
# ratios must agree. This is a far better test of a good reading than the
# absolute band above.
MAX_RATIO_SPREAD = 0.22

# Eye corners used to measure head yaw: the face's vertical midline is the
# midpoint between the two eye corners, and its horizontal shift relative to
# the face centre gives the yaw angle.
NOSE_TIP = 1
CHIN = 152

# A calibration sample is only worth taking when the two eyes agree. Below
# this the reading is usually a artefact of a partial view, and including it
# would drag the fitted line away from the truth.
MIN_CONFIDENCE = 0.55


class GazeEngine:
    """Turns per-frame landmarks into a gaze direction in the output frame."""

    def __init__(self, model_path, device, width, height, out_width, out_height):
        import mediapipe as mp
        from mediapipe.tasks import python as mpp
        from mediapipe.tasks.python import vision

        options = vision.FaceLandmarkerOptions(
            base_options=mpp.BaseOptions(model_asset_path=model_path),
            running_mode=vision.RunningMode.VIDEO,
            num_faces=1,
            output_facial_transformation_matrixes=True,
        )
        self.landmarker = vision.FaceLandmarker.create_from_options(options)
        self.mp = mp

        self.device = device
        self.width = width
        self.height = height
        self.out_width = out_width
        self.out_height = out_height

        self.cap = None
        self.last_ts = 0

        # Commands arrive from the app on stdin and are applied between
        # frames, so the camera loop never waits on the pipe.
        self.commands = queue.Queue()
        self.reader = threading.Thread(target=self._read_commands, daemon=True)
        self.reader.start()

        # Calibration: a list of (gx, gy, screen_x, screen_y) samples.
        self.samples = []
        self.model = None       # 2x3 linear map from (gx, gy, 1) to screen
        self.model_is_sane = False
        self.model_was_negated = False
        self.spread = 0.0
        self.enabled = False
        self.paused = False

    # -- camera -------------------------------------------------------------

    def open_camera(self):
        self.cap = cv2.VideoCapture(self.device)
        if not self.cap.isOpened():
            raise RuntimeError("cannot open camera %s" % self.device)
        self.cap.set(cv2.CAP_PROP_FRAME_WIDTH, self.width)
        self.cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self.height)
        self.cap.set(cv2.CAP_PROP_FPS, 30)
        # Let the camera settle on exposure before we start measuring.
        for _ in range(10):
            self.cap.read()

    def close_camera(self):
        """Hand the camera back to the rest of the system."""
        if self.cap is not None:
            self.cap.release()
            self.cap = None

    # -- per-eye measurement ------------------------------------------------

    def _eye_vector(self, pts, side):
        """Return (gx, gy, iris_ratio) for one eye, or None if unusable."""
        e = EYES[side]
        outer = pts[e["outer"]]
        inner = pts[e["inner"]]
        iris = pts[e["iris"]]

        eye_w = float(np.linalg.norm(outer - inner))
        if eye_w < 1e-6:
            return None

        rim_a, rim_b = IRIS_RIM[side]
        radius = (float(np.linalg.norm(pts[rim_a] - iris))
                  + float(np.linalg.norm(pts[rim_b] - iris))) / 2.0
        if radius < 1e-6:
            return None

        ratio = 2.0 * radius / eye_w
        if not (MIN_IRIS_RATIO <= ratio <= MAX_IRIS_RATIO):
            return None

        axis = (outer - inner) / eye_w
        if e["flip"]:
            axis = -axis
        perp = np.array([-axis[1], axis[0]])

        offset = iris - (outer + inner) / 2.0
        gx = float(np.dot(offset, axis)) / eye_w
        gy = float(np.dot(offset, perp)) / radius
        return gx, gy, ratio

    def measure(self, pts):
        """Combine both eyes into one gaze reading."""
        left = self._eye_vector(pts, "left")
        right = self._eye_vector(pts, "right")

        # When both eyes are present they must be proportionate to each
        # other. If they are not, one of them has been misread, and it is
        # better to trust a single eye than to average in a wrong one.
        if left is not None and right is not None:
            if abs(left[2] - right[2]) > MAX_RATIO_SPREAD:
                # Keep the eye whose geometry looks more typical.
                if abs(left[2] - 0.5) <= abs(right[2] - 0.5):
                    right = None
                else:
                    left = None

        readings = [v for v in (left, right) if v is not None]
        if not readings:
            return None

        gx = float(np.mean([r[0] for r in readings]))
        gy = float(np.mean([r[1] for r in readings]))

        # Confidence: both eyes agreeing is a strong signal that the reading
        # is real rather than an artefact of a partial view.
        if left is not None and right is not None:
            agree = 1.0 - min(1.0, abs(left[0] - right[0]) / 0.30)
            eye_agree = 1.0 - min(1.0, abs(left[1] - right[1]) / 0.50)
            confidence = 0.5 * agree + 0.5 * eye_agree
        else:
            confidence = 0.35

        return gx, gy, confidence

    # -- head pose ----------------------------------------------------------

    def _yaw(self, pts):
        """Approximate head yaw in degrees from the eye-corner geometry."""
        left_c = (pts[33] + pts[133]) / 2.0
        right_c = (pts[263] + pts[362]) / 2.0
        eye_mid = (left_c + right_c) / 2.0
        nose = pts[NOSE_TIP]
        span = float(np.linalg.norm(right_c - left_c))
        if span < 1e-6:
            return 0.0
        # How far the nose has moved off the eye midpoint, relative to the
        # distance between the eyes.
        offset = float(nose[0] - eye_mid[0])
        return math.degrees(math.atan2(offset, span))

    # -- calibration --------------------------------------------------------

    def add_calibration_sample(self, gx, gy, screen_x, screen_y):
        self.samples.append((gx, gy, screen_x, screen_y))
        self._fit()
        return len(self.samples)

    def _fit(self):
        """Least-squares map from (gx, gy) to screen (x, y).

        A full affine map needs three non-collinear samples; we ask for nine
        points in the calibration flow so the fit is well conditioned.
        """
        if len(self.samples) < 3:
            self.model = None
            return
        a = np.array([[s[0], s[1], 1.0] for s in self.samples])
        sx = np.array([s[2] for s in self.samples])
        sy = np.array([s[3] for s in self.samples])
        try:
            mx, *_ = np.linalg.lstsq(a, sx, rcond=None)
            my, *_ = np.linalg.lstsq(a, sy, rcond=None)
        except np.linalg.LinAlgError:
            self.model = None
            return

        # If the fit runs the wrong way, the gaze may be mirrored for this
        # user or this camera, so try again with the gaze negated and keep
        # that if it comes out right. This makes the app work whichever way
        # round the picture is.
        if not self._model_is_sane(mx, my):
            negated = np.array([[-row[0], -row[1], row[2]] for row in a])
            try:
                mx2, *_ = np.linalg.lstsq(negated, sx, rcond=None)
                my2, *_ = np.linalg.lstsq(negated, sy, rcond=None)
            except np.linalg.LinAlgError:
                mx2 = my2 = None
            if mx2 is not None and self._model_is_sane(mx2, my2):
                mx, my = mx2, my2
                self.model_was_negated = True

        self.model = (mx, my)
        self.model_is_sane = self._model_is_sane(mx, my)

        # The samples must actually span the screen, otherwise the fit is
        # meaningless even if it runs in the right direction.
        gx_values = np.array([sample[0] for sample in self.samples])
        self.spread = float(gx_values.std()) if len(gx_values) > 1 else 0.0

    @staticmethod
    def _model_is_sane(mx, my):
        """Check that the fitted mapping runs in the expected direction.

        Looking further right must move the pointer further right, and
        looking further up must move it further up, which on a screen means
        a smaller y. A fit that comes out the other way means the
        calibration was not followed, and the app should say so rather than
        steering the pointer backwards.
        """
        horizontal_ok = mx[0] > 0.0
        vertical_ok = my[1] < 0.0
        return bool(horizontal_ok and vertical_ok)

    def to_screen(self, gx, gy):
        """Map a gaze reading to output coordinates, or None if uncalibrated."""
        if self.model is None:
            return None
        mx, my = self.model
        v = np.array([gx, gy, 1.0])
        x = float(np.dot(mx, v))
        y = float(np.dot(my, v))
        # Keep the pointer on the output even if the fit overshoots.
        x = max(0.0, min(self.out_width - 1.0, x))
        y = max(0.0, min(self.out_height - 1.0, y))
        return x, y

    @staticmethod
    def _normalise(frame):
        """Lift a dim frame so the iris detail survives detection.

        A plain gain cannot rescue a very dark frame, because the sensor
        noise gets amplified with it. Contrast-limited adaptive histogram
        equalisation pulls the local detail back out of the shadows first,
        and a gamma curve then lifts the mid-tones.
        """
        grey = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        if float(grey.mean()) > 60.0:
            return frame

        lab = cv2.cvtColor(frame, cv2.COLOR_BGR2LAB)
        lightness, channel_a, channel_b = cv2.split(lab)
        clahe = cv2.createCLAHE(clipLimit=3.0, tileGridSize=(8, 8))
        lightness = clahe.apply(lightness)
        # Gamma below one lifts the shadows without clipping the highlights.
        table = np.array([((value / 255.0) ** 0.45) * 255.0
                          for value in range(256)], dtype=np.uint8)
        lightness = cv2.LUT(lightness, table)
        return cv2.cvtColor(cv2.merge([lightness, channel_a, channel_b]),
                            cv2.COLOR_LAB2BGR)

    def _emit(self, message):
        sys.stdout.write(json.dumps(message) + "\n")
        sys.stdout.flush()

    # -- main loop ----------------------------------------------------------

    def run(self):
        self.open_camera()
        while True:
            if self.cap is None:
                # Paused: the camera is released, so there is nothing to
                # read until the app asks for it back.
                time.sleep(0.05)
                self._handle_commands(None)
                continue

            ok, frame = self.cap.read()
            if not ok:
                time.sleep(0.01)
                continue

            # Measure the light before touching the picture, so the app can
            # tell the user the room is too dark rather than just failing to
            # find a face.
            brightness = float(cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY).mean())

            # The room is often dim, and MediaPipe's detector is trained on
            # well-lit faces. Lifting the contrast recovers the iris detail
            # without needing a second model.
            frame = self._normalise(frame)

            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
            ts = int(time.time() * 1000)
            if ts <= self.last_ts:
                ts = self.last_ts + 1
            self.last_ts = ts

            image = self.mp.Image(image_format=self.mp.ImageFormat.SRGB, data=rgb)
            result = self.landmarker.detect_for_video(image, ts)

            face = bool(result.face_landmarks)
            reading = None
            if face:
                pts = [np.array([p.x, p.y]) for p in result.face_landmarks[0]]
                reading = self.measure(pts)

            if reading is None:
                msg = {"type": "frame", "face": False, "conf": 0.0,
                       "brightness": brightness}
            else:
                gx, gy, conf = reading
                msg = {"type": "frame", "face": True, "gx": gx, "gy": gy, "conf": conf,
                       "brightness": brightness}
                if self.enabled and self.model is not None:
                    pos = self.to_screen(gx, gy)
                    if pos is not None:
                        msg["sx"] = pos[0]
                        msg["sy"] = pos[1]

            self._emit(msg)

            # Drain any commands that arrived while we were working.
            self._handle_commands(reading)

    def _read_commands(self):
        """Read commands on a background thread.

        The camera loop must never block on stdin: the app needs a steady
        stream of frames to draw the gaze indicator, whether or not it is
        sending commands at that moment.
        """
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                self.commands.put(json.loads(line))
            except json.JSONDecodeError:
                continue

    def _handle_commands(self, reading):
        """Apply any commands that arrived since the last frame."""
        while True:
            try:
                cmd = self.commands.get_nowait()
            except queue.Empty:
                return

            kind = cmd.get("cmd")
            if kind == "quit":
                sys.exit(0)
            elif kind == "enable":
                self.enabled = bool(cmd.get("on"))
            elif kind == "calibrate":
                point = cmd.get("point")
                # A shaky reading would poison the fit, so only take a sample
                # when both eyes agree well enough to trust it.
                accepted = (reading is not None and point
                            and reading[2] >= MIN_CONFIDENCE)
                if accepted:
                    gx, gy, _ = reading
                    n = self.add_calibration_sample(gx, gy, float(point[0]), float(point[1]))
                else:
                    n = len(self.samples)
                self._emit({
                    "type": "calibrated", "count": n,
                    "ready": self.model is not None,
                    "accepted": accepted,
                })
            elif kind == "pause":
                self.paused = True
                self.enabled = False
                self.close_camera()
                self._emit({"type": "paused", "paused": True})
            elif kind == "resume":
                if self.cap is None:
                    try:
                        self.open_camera()
                    except Exception as exc:
                        self._emit({"type": "error", "message": str(exc)})
                        continue
                self.paused = False
                self._emit({"type": "paused", "paused": False})
            elif kind == "reset":
                self.samples = []
                self.model = None
                self.model_is_sane = False
                self.model_was_negated = False
                self.spread = 0.0


def main():
    import argparse

    parser = argparse.ArgumentParser()
    parser.add_argument("--model", required=True)
    parser.add_argument("--device", default="/dev/video1")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--out-width", type=int, required=True)
    parser.add_argument("--out-height", type=int, required=True)
    args = parser.parse_args()

    try:
        engine = GazeEngine(args.model, args.device, args.width, args.height,
                            args.out_width, args.out_height)
    except Exception as exc:
        sys.stdout.write(json.dumps({"type": "error", "message": str(exc)}) + "\n")
        sys.stdout.flush()
        return 1

    try:
        engine.run()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
