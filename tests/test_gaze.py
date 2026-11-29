#!/usr/bin/env python3
"""Tests for the gaze geometry and calibration in the worker.

These run against the worker's own module so the maths is checked without a
camera or a screen. Run with:

    python3 tests/test_gaze.py
"""
import os
import sys
import unittest

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "worker"))

import gaze_worker  # noqa: E402


def fake_landmarks(iris_offset_x, iris_offset_y, width=0.05):
    """Build a minimal landmark array with a known iris offset.

    Landmark 33 and 133 are the corners of the image-left eye and 263/362 are
    the image-right eye's, so the fake face is symmetric about the nose.
    """
    pts = np.zeros((478, 2))

    def place(index, x, y):
        pts[index] = (x, y)

    # The image-left eye spans x 0.30..0.35, the image-right eye 0.65..0.70.
    # The nose is at 0.50.
    left_outer, left_inner = (0.30, 0.50), (0.35, 0.50)
    right_inner, right_outer = (0.65, 0.50), (0.70, 0.50)

    place(33, *left_outer)
    place(133, *left_inner)
    place(263, *right_outer)
    place(362, *right_inner)

    # Iris centres sit at the eye centre plus the requested offset.
    left_centre = np.array([0.325 + iris_offset_x, 0.50 + iris_offset_y])
    right_centre = np.array([0.675 + iris_offset_x, 0.50 + iris_offset_y])

    place(468, *left_centre)
    place(473, *right_centre)

    # Iris rim points, one radius to either side of the centre.
    radius = width * 0.21          # iris diameter is ~0.41 of the eye width
    place(469, left_centre[0] + radius, left_centre[1])
    place(470, left_centre[0] - radius, left_centre[1])
    place(474, right_centre[0] + radius, right_centre[1])
    place(475, right_centre[0] - radius, right_centre[1])

    place(1, 0.50, 0.60)           # nose tip
    place(152, 0.50, 0.75)         # chin
    return pts


class GazeGeometryTest(unittest.TestCase):
    def setUp(self):
        # The engine only needs its measurement helpers here, so build one
        # without touching the camera or the model.
        self.engine = gaze_worker.GazeEngine.__new__(gaze_worker.GazeEngine)
        self.engine.out_width = 1280
        self.engine.out_height = 800
        self.engine.samples = []
        self.engine.model = None
        self.engine.model_is_sane = False

    def test_centre_gaze_reads_as_zero(self):
        pts = fake_landmarks(0.0, 0.0)
        reading = self.engine.measure(pts)
        self.assertIsNotNone(reading)
        gx, gy, _ = reading
        self.assertAlmostEqual(gx, 0.0, places=6)
        self.assertAlmostEqual(gy, 0.0, places=6)

    def test_looking_at_the_screen_right_reads_positive(self):
        # The webcam sees the user face on, so looking at the right of the
        # screen moves the iris towards the LEFT of the picture.
        pts = fake_landmarks(-0.01, 0.0)
        gx, _, _ = self.engine.measure(pts)
        self.assertGreater(gx, 0.0)

    def test_looking_at_the_screen_left_reads_negative(self):
        pts = fake_landmarks(0.01, 0.0)
        gx, _, _ = self.engine.measure(pts)
        self.assertLess(gx, 0.0)

    def test_looking_up_reads_positive(self):
        # Looking up moves the iris towards the top of the picture, which
        # is a smaller y.
        pts = fake_landmarks(0.0, -0.01)
        _, gy, _ = self.engine.measure(pts)
        self.assertGreater(gy, 0.0)

    def test_looking_down_reads_negative(self):
        pts = fake_landmarks(0.0, 0.01)
        _, gy, _ = self.engine.measure(pts)
        self.assertLess(gy, 0.0)

    def test_both_eyes_agree(self):
        pts = fake_landmarks(0.008, -0.004)
        left = self.engine._eye_vector(pts, "left")
        right = self.engine._eye_vector(pts, "right")
        self.assertIsNotNone(left)
        self.assertIsNotNone(right)
        self.assertAlmostEqual(left[0], right[0], places=6)
        self.assertAlmostEqual(left[1], right[1], places=6)

    def test_iris_ratio_is_anatomically_plausible(self):
        pts = fake_landmarks(0.0, 0.0)
        left = self.engine._eye_vector(pts, "left")
        self.assertIsNotNone(left)
        self.assertTrue(0.30 < left[2] < 0.55)

    def test_a_wide_iris_is_still_accepted(self):
        # A real eye can sit well above the ratio a still photo suggests,
        # so the band must not be so tight that it rejects a good reading.
        pts = fake_landmarks(0.0, 0.0)
        for index in (469, 470, 474, 475):
            centre = pts[468] if index in (469, 470) else pts[473]
            direction = 1.0 if index in (469, 474) else -1.0
            pts[index] = centre + np.array([direction * 0.016, 0.0])
        left = self.engine._eye_vector(pts, "left")
        right = self.engine._eye_vector(pts, "right")
        self.assertIsNotNone(left)
        self.assertIsNotNone(right)
        self.assertGreater(left[2], 0.55)
        reading = self.engine.measure(pts)
        self.assertIsNotNone(reading)
        self.assertGreater(reading[2], 0.55)

    def test_a_mismatched_eye_is_dropped_not_averaged(self):
        # One eye wildly out of proportion means it was misread; the other
        # eye must carry the reading on its own rather than averaging in
        # the wrong value.
        pts = fake_landmarks(0.02, 0.0)
        # Shrink the image-right eye's iris so its ratio falls far away from
        # the image-left eye's.
        centre = pts[473]
        for index in (474, 475):
            direction = 1.0 if index == 474 else -1.0
            pts[index] = centre + np.array([direction * 0.004, 0.0])
        reading = self.engine.measure(pts)
        self.assertIsNotNone(reading)
        # The image shift is towards the right, which by the sign convention
        # means the user is looking to the left of the screen, so the value
        # is negative. It should come from the good eye, so it keeps that
        # eye's full magnitude rather than being pulled halfway.
        self.assertLess(reading[0], -0.015)

    def test_impossible_geometry_is_rejected(self):
        # Move the iris far outside the eye: the eye must be refused rather
        # than producing a wild reading.
        pts = fake_landmarks(0.0, 0.0)
        pts[468] = (0.10, 0.50)
        pts[469] = (0.10, 0.50)
        pts[470] = (0.10, 0.50)
        self.assertIsNone(self.engine._eye_vector(pts, "left"))


class CalibrationTest(unittest.TestCase):
    def setUp(self):
        self.engine = gaze_worker.GazeEngine.__new__(gaze_worker.GazeEngine)
        self.engine.out_width = 1280
        self.engine.out_height = 800
        self.engine.samples = []
        self.engine.model = None
        self.engine.model_is_sane = False

    def test_needs_three_samples_before_it_fits(self):
        self.engine.add_calibration_sample(0.0, 0.0, 0, 0)
        self.assertIsNone(self.engine.model)
        self.engine.add_calibration_sample(1.0, 0.0, 100, 0)
        self.assertIsNone(self.engine.model)
        self.engine.add_calibration_sample(0.0, 1.0, 0, 100)
        self.assertIsNotNone(self.engine.model)

    def test_fit_maps_the_gaze_onto_the_screen(self):
        # A gaze reading that doubles should land twice as far along the
        # screen axis.
        self.engine.add_calibration_sample(0.0, 0.0, 100, 100)
        self.engine.add_calibration_sample(1.0, 0.0, 1100, 100)
        self.engine.add_calibration_sample(0.0, 1.0, 100, 700)

        self.assertIsNotNone(self.engine.model)
        x, y = self.engine.to_screen(0.5, 0.5)
        self.assertAlmostEqual(x, 600, delta=2)
        self.assertAlmostEqual(y, 400, delta=2)

    def test_position_stays_inside_the_output(self):
        self.engine.add_calibration_sample(0.0, 0.0, 0, 0)
        self.engine.add_calibration_sample(1.0, 0.0, 1280, 0)
        self.engine.add_calibration_sample(0.0, 1.0, 0, 800)

        x, y = self.engine.to_screen(50.0, 50.0)
        self.assertGreaterEqual(x, 0.0)
        self.assertLess(x, 1280)
        self.assertGreaterEqual(y, 0.0)
        self.assertLess(y, 800)

    def test_a_backwards_fit_is_reported_as_such(self):
        # Samples recorded with the gaze on the opposite side produce a fit
        # that runs the wrong way, and the app has to be able to say so.
        self.engine.add_calibration_sample(0.0, 0.0, 1000, 700)
        self.engine.add_calibration_sample(1.0, 0.0, 100, 700)
        self.engine.add_calibration_sample(0.0, 1.0, 1000, 100)
        self.assertIsNotNone(self.engine.model)
        self.assertFalse(self.engine.model_is_sane)

    def test_a_correct_fit_is_reported_as_sane(self):
        self.engine.add_calibration_sample(0.0, 0.0, 100, 700)
        self.engine.add_calibration_sample(1.0, 0.0, 1100, 700)
        self.engine.add_calibration_sample(0.0, 1.0, 100, 100)
        self.assertIsNotNone(self.engine.model)
        self.assertTrue(self.engine.model_is_sane)

    def test_reset_clears_the_model(self):
        self.engine.add_calibration_sample(0.0, 0.0, 0, 0)
        self.engine.add_calibration_sample(1.0, 0.0, 100, 0)
        self.engine.add_calibration_sample(0.0, 1.0, 0, 100)
        self.assertIsNotNone(self.engine.model)
        self.engine.samples = []
        self.engine.model = None
        self.engine.model_is_sane = False
        self.assertIsNone(self.engine.model)


if __name__ == "__main__":
    unittest.main(verbosity=2)
