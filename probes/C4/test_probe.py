import pickle
import sqlite3
import unittest
from unittest.mock import patch

from probe import predict, read_trace, score_targets, select_signals, tune_history

import numpy as np
import pandas as pd


class ProbeTest(unittest.TestCase):
    def test_extrapolates_a_line_from_past_and_current_points(self):
        seconds = np.array([0, .14, .29, .45, .59, .78, .87, 1.02, 1.18])
        position_mm = 7 + 4 * seconds
        position_mm[-1] = 1000
        np.testing.assert_allclose(predict(seconds, position_mm, [7], 8), [13.08])

    def test_keeps_the_current_sample_and_checks_exactly_half_a_second_ahead(self):
        seconds = np.array([0, .11, .23, .36, .54, .68, .83, .99, 1.12, 1.28, 1.56])
        position_mm = 7 + 4 * seconds
        origins, current, future = score_targets(seconds, position_mm, history=8)
        np.testing.assert_array_equal(origins, [7])
        np.testing.assert_allclose(current, [10.96])
        np.testing.assert_allclose(future, [12.96])

    def test_removes_identical_samples_at_the_same_time(self):
        seconds = np.arange(40) / 10
        amplitude_cm = 2 * seconds
        frame = pd.DataFrame({
            "time": np.insert(seconds, 10, seconds[10]),
            "amplitude": np.insert(amplitude_cm, 10, amplitude_cm[10]),
        })
        with sqlite3.connect(":memory:") as db:
            db.execute("CREATE TABLE signal(id, df_signal)")
            db.execute("INSERT INTO signal VALUES (1, ?)", (pickle.dumps(frame),))
            time, position_mm = read_trace(db, 1)

        np.testing.assert_array_equal(time, seconds)
        np.testing.assert_allclose(position_mm, 10 * amplitude_cm)

    def test_tunes_on_the_fitted_traces_and_uses_the_full_history_range(self):
        seconds = np.arange(120) / 64
        position_mm = seconds**2
        self.assertEqual(tune_history([(seconds, position_mm)]), 8)
        with patch("probe.predict", side_effect=lambda t, y, i, k: np.full(len(i), 32 - k)) as model:
            self.assertEqual(tune_history([(seconds, np.zeros_like(seconds))]), 32)
        self.assertEqual([call.args[3] for call in model.call_args_list], list(range(8, 33)))

    def test_selects_one_eligible_signal_per_patient_and_splits_by_patient(self):
        with sqlite3.connect(":memory:") as db:
            db.executescript("""
                CREATE TABLE researchnumber(id, patient_id);
                CREATE TABLE signal(id, research_number_id, modality, is_corrupted);
            """)
            for patient in range(1, 25):
                db.executemany("INSERT INTO researchnumber VALUES (?, ?)", [
                    (patient, patient), (patient + 25, patient),
                ])
                db.executemany("INSERT INTO signal VALUES (?, ?, ?, ?)", [
                    (patient, patient, "LINAC", 0),
                    (patient + 25, patient + 25, "LINAC", 0),
                    (patient - 50, patient, "LINAC", 1),
                    (patient - 100, patient, "4DCT", 0),
                ])
            fit, test = select_signals(db)
            self.assertEqual((fit, test), select_signals(db))

        self.assertEqual(len(fit), 10)
        self.assertEqual(len(test), 10)
        self.assertEqual(len({patient for patient, _ in fit + test}), 20)
        self.assertTrue(all(signal == patient for patient, signal in fit + test))


if __name__ == "__main__":
    unittest.main()
