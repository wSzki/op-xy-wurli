"""Mathematical and checked-in-output contracts for the table generator."""
import importlib.util
import math
from pathlib import Path
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("gen_tables", ROOT / "tools/gen_tables.py")
tables = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(tables)


class InterpolationTests(unittest.TestCase):
    def test_geometric_midpoints_and_register_break(self):
        # The halfway value between positive endpoints is their geometric mean.
        # Neither side may borrow the other side's endpoint at the 52/53 break.
        knots = [(33, 1.0), (51, 16.0), (54, 0.25), (96, 4.0)]
        self.assertEqual(tables.log_interp_by_side(42, knots), 4.0)
        self.assertEqual(tables.log_interp_by_side(75, knots), 1.0)
        self.assertEqual(tables.log_interp_by_side(52, knots), 16.0)
        self.assertEqual(tables.log_interp_by_side(53, knots), 0.25)
        self.assertEqual(tables.log_interp_by_side(0, knots), 1.0)
        self.assertEqual(tables.log_interp_by_side(127, knots), 4.0)
        for midi, value in knots:
            with self.subTest(midi=midi):
                self.assertEqual(tables.log_interp_by_side(midi, knots), value)

    def test_pickup_swing_between_knots(self):
        # Physical mm per model displacement unit (openwurli swing_scale 1.0),
        # independently evaluated geometric interpolation on both knot sides.
        for midi, expected in [(34, 2.453315184), (61, 1.093076626)]:
            with self.subTest(midi=midi):
                self.assertAlmostEqual(tables.pickup_swing_mm(midi), expected, delta=5e-10)

    def test_pickup_swing_preserves_knots_and_clamps(self):
        # The Q31 amplitude headroom (DS_SCALE) is not a physical swing reduction.
        for midi, swing in tables.PROVISIONAL_FF_SWING_MM:
            with self.subTest(midi=midi):
                self.assertEqual(tables.pickup_swing_mm(midi), swing)
        self.assertEqual(tables.pickup_swing_mm(0), 2.46)
        self.assertEqual(tables.pickup_swing_mm(127), 0.21)
        with patch.object(tables, "PROVISIONAL_FF_SWING_MM", [(33, 0.001), (53, 0.001)]):
            self.assertEqual(tables.pickup_swing_mm(33), 0.02)
            self.assertEqual(tables.pickup_swing_mm(53), 0.02)

    def test_air_drag_uses_the_same_positive_endpoint_contract(self):
        # Three equal log steps multiply to the endpoint ratio.
        self.assertAlmostEqual(tables.air_drag_db_per_mm(34) ** 3,
                               0.259 ** 2 * 0.356, delta=1e-15)
        self.assertAlmostEqual(tables.air_drag_db_per_mm(61) ** 3,
                               1.633 ** 2 * 2.381, delta=1e-14)
        for midi, value in tables.AIR_DRAG_DB_PER_MM:
            with self.subTest(midi=midi):
                self.assertEqual(tables.air_drag_db_per_mm(midi), value)
        self.assertEqual(tables.air_drag_db_per_mm(0), 0.259)
        self.assertEqual(tables.air_drag_db_per_mm(127), 27.02)


class PickupProxyTests(unittest.TestCase):
    def test_identity_is_one_high_passed_fundamental(self):
        # A unit sine has Fourier amplitude one. This proxy sums amplitudes in
        # quadrature (not time-domain RMS), so no additional sqrt(2) belongs here.
        expected = 440.0 / math.hypot(440.0, 200.0)
        self.assertAlmostEqual(tables.rms_proxy(lambda displacement: displacement,
                                               440.0, 200.0), expected, delta=1e-12)
        self.assertAlmostEqual(expected, 0.9103664774626047, delta=1e-12)

    def test_even_law_discards_dc_and_filters_second_harmonic(self):
        # sin(theta)^2 = (1 - cos(2 theta))/2: DC is excluded and H2 has
        # amplitude 1/2. A constant rest-point offset must make no difference.
        expected = 0.5 * 880.0 / math.hypot(880.0, 200.0)
        self.assertAlmostEqual(tables.rms_proxy(lambda displacement: displacement ** 2 + 3.0,
                                               440.0, 200.0), expected, delta=1e-12)

    def test_odd_law_combines_distinct_harmonic_weights(self):
        # sin(theta)^3 = (3 sin(theta) - sin(3 theta))/4.
        h1 = 0.75 * 440.0 / math.hypot(440.0, 200.0)
        h3 = 0.25 * 1320.0 / math.hypot(1320.0, 200.0)
        self.assertAlmostEqual(tables.rms_proxy(lambda displacement: displacement ** 3,
                                               440.0, 200.0), math.hypot(h1, h3), delta=1e-12)


class GeneratedHeaderTests(unittest.TestCase):
    def test_regeneration_is_repeatable_and_matches_checked_in_header(self):
        generated = tables.emit().encode("utf-8")
        self.assertTrue(generated == tables.emit().encode("utf-8"),
                        "table generation must be deterministic")
        self.assertTrue(generated == (ROOT / "wurli_tables.h").read_bytes(),
                        "run tools/gen_tables.py and check in the regenerated header")


if __name__ == "__main__":
    unittest.main()
