"""Closed-loop acceptance and the documented limitations of the literal defaults."""
import pytest

from sim.tests.closed_loop import scenario


@pytest.mark.parametrize("distance", [.7, 3])
def test_convergence_preset_settles_inside_band_without_oscillation(distance):
    result = scenario(distance, profile="convergence")
    assert result["in_band"]
    assert result["last"]["v"] == 0
    assert result["last"]["w"] == 0
    velocities = [row["v"] for row in result["samples"]]
    if distance < 1:
        assert max(velocities) == 0
        assert result["final"] < 1.1
    else:
        assert min(velocities) == 0
        assert result["final"] > 1.8


def test_literal_defaults_stop_at_reverse_budget_and_approach_top_edge_asymptotically():
    near = scenario(.7)
    assert not near["in_band"]
    assert near["last"]["debug"]["budget_exhausted"]
    assert near["last"]["v"] == 0
    far = scenario(3)
    assert 2 < far["final"] < 2.05
    assert 0 < far["last"]["v"] < .001


def test_closed_loop_applies_optional_actuator_delay_and_lag():
    immediate = scenario(3,seconds=1,profile="convergence")
    dynamics = scenario(3,seconds=1,profile="convergence",
                        follow_config=dict(command_delay_s=.3,actuator_lag_s=.2))
    assert dynamics["final"] > immediate["final"]
    assert any(abs(row["v"]-row["applied_v"])>.01 for row in dynamics["samples"])
