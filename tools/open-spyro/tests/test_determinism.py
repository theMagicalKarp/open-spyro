"""first_state_divergence: the run-twice check's comparison."""

from open_spyro.native import first_state_divergence


def test_identical_runs() -> None:
    lines = ["1 00000000000000aa", "2 00000000000000bb"]
    assert first_state_divergence(lines, list(lines)) is None


def test_reports_first_differing_vsync() -> None:
    a = ["1 aa", "2 bb", "3 cc"]
    b = ["1 aa", "2 b0", "3 c0"]
    assert first_state_divergence(a, b) == "VSync 2: bb != b0"


def test_run_that_ended_early() -> None:
    assert first_state_divergence(["1 aa", "2 bb"], ["1 aa"]) == "VSync 2: one run ended early"
