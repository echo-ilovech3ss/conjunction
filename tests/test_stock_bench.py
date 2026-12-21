import importlib.util
import pathlib
import pytest

SPEC = importlib.util.spec_from_file_location(
    "stock_bench", pathlib.Path(__file__).resolve().parents[1] / "scripts" / "stock-bench.py"
)
bench = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(bench)


def make_run(**overrides):
    base = {
        "run_id": "r1",
        "pair_id": "p1",
        "arm": "A",
        "order": "AB",
        "image_digest": "sha256:aaa",
        "commit": "c1dd527",
        "device": "laptop-1",
        "profile": "balanced",
        "scenario": "idle",
        "elapsed_s": 1800,
        "energy_start_uWh": 50_000_000,
        "energy_end_uWh": 49_000_000,
        "uncertainty_Wh": 0.05,
        "completed": True,
        "errors": [],
    }
    base.update(overrides)
    return base


def test_one_wh_over_30_minutes_is_two_watts():
    wh, watts = bench.compute_run_power(make_run())
    assert wh == pytest.approx(1.0, rel=1e-9)
    assert watts == pytest.approx(2.0, rel=1e-9)


def test_rejects_charging_missing_sensor_incomplete_and_switched_device():
    with pytest.raises(ValueError, match="charging"):
        bench.compute_run_power(make_run(energy_start_uWh=40_000_000, energy_end_uWh=41_000_000))
    with pytest.raises(ValueError, match="sensor"):
        bench.compute_run_power(make_run(energy_end_uWh=None))
    with pytest.raises(ValueError, match="incomplete"):
        bench.compute_run_power(make_run(completed=False))
    with pytest.raises(ValueError, match="switched device"):
        bench.summarize_pairs(
            [
                make_run(run_id="r1", arm="A", device="laptop-1"),
                make_run(run_id="r2", arm="B", device="laptop-2"),
            ],
            "A",
            "B",
        )


def test_paired_summary_median_and_bootstrap_ci():
    runs = [
        make_run(run_id="r1", pair_id="p1", arm="A", energy_end_uWh=49_000_000),
        make_run(run_id="r2", pair_id="p1", arm="B", energy_end_uWh=49_250_000),
        make_run(run_id="r3", pair_id="p2", arm="A", energy_end_uWh=48_800_000),
        make_run(run_id="r4", pair_id="p2", arm="B", energy_end_uWh=49_100_000),
    ]
    out = bench.summarize_pairs(runs, "A", "B")
    assert out["pair_count"] == 2
    assert out["median_delta_W"] == pytest.approx(-0.55, rel=1e-4)
    assert out["ci95_delta_W"][1] < 0.0
