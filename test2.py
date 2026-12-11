#!/usr/bin/env python3
"""Test file for the emergency-response simulator and plan validator."""

from __future__ import annotations

import csv
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent
A2_ROOT = (
    ROOT / "Assignment_2_Emergency_Response"
    if (ROOT / "Assignment_2_Emergency_Response").is_dir()
    else ROOT
)
CITY_DIR = A2_ROOT / "city" if (A2_ROOT / "city").is_dir() else None
SCENARIOS_DIR = (
    A2_ROOT / "Scenarios"
    if (A2_ROOT / "Scenarios").is_dir()
    else ROOT / "Scenarios"
)

CITY_INPUTS = (
    "city_graph.json",
    "responders.csv",
    "road_probabilities.json",
    "traffic_probabilities.json",
    "observed_traffic.csv",
    "road_reports.csv",
)
PLAN_FIELDS = {"responder_id", "incident_id", "path", "time"}

SIM_TIMEOUT = float(os.environ.get("SIM_TIMEOUT", "1800"))
MAX_SCENARIOS = int(os.environ.get("MAX_SCENARIOS", "1"))
RUN_BOTH_MODES = os.environ.get("RUN_BOTH_MODES", "1").strip() in ("1", "true", "yes")
ONLY_SCENARIO = os.environ.get("ONLY_SCENARIO", "").strip()


def _is_within_shifts(
    start_time: float,
    end_time: float,
    shifts: list[tuple[float, float]] | None,
) -> bool:
    if not shifts:
        return True
    return any(
        shift_start <= start_time and end_time < shift_end
        for shift_start, shift_end in shifts
    )


def validate_plan(plan: Any, scenario: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    if not isinstance(plan, list) or any(
        not isinstance(item, dict) or set(item) != PLAN_FIELDS for item in plan
    ):
        return ["schema"]

    responders = scenario["responders"]
    incidents = scenario["incidents"]
    nodes = set(scenario["nodes"])
    roads = scenario["roads"]
    blocked = scenario.get("blocked_roads", set())
    responder_intervals: dict[str, list[tuple[float, float]]] = {}
    responder_locations = {key: value["location"] for key, value in responders.items()}
    dispatched_caps_by_incident: dict[str, set[str]] = {}

    for item in plan:
        responder_id = item["responder_id"]
        incident_id = item["incident_id"]
        path = item["path"]
        when = item["time"]
        if responder_id not in responders:
            errors.append("unknown_responder")
            continue
        if incident_id not in incidents:
            errors.append("unknown_incident")
            continue

        incident = incidents[incident_id]
        responder = responders[responder_id]
        if "capabilities" in incident:
            required_caps: set[str] = set(incident["capabilities"])
        elif "capability" in incident:
            required_caps = {incident["capability"]}
        else:
            required_caps = set()

        if not isinstance(path, list) or not path:
            errors.append("empty_path")
            continue
        if (
            not isinstance(when, (int, float))
            or isinstance(when, bool)
            or not math.isfinite(when)
            or when < 0
        ):
            errors.append("invalid_time")
            continue
        if required_caps and not (required_caps & responder["capabilities"]):
            errors.append("capability")
        dispatched_caps_by_incident.setdefault(incident_id, set()).update(
            responder["capabilities"]
        )

        if when < incident["known"]:
            errors.append("starts_before_known")
        if when < responder.get("available_at", 0):
            errors.append("responder_unavailable")
        if path[0] != responder_locations[responder_id]:
            errors.append("wrong_origin")
        if path[-1] != incident["location"]:
            errors.append("wrong_destination")
        if any(node not in nodes for node in path) or any(
            (source, target) not in roads for source, target in zip(path, path[1:])
        ):
            errors.append("invalid_path")
            continue
        if any((source, target) in blocked for source, target in zip(path, path[1:])):
            errors.append("blocked_road")

        route_time = sum(roads[(source, target)] for source, target in zip(path, path[1:]))
        if when + route_time > incident["deadline"]:
            errors.append("missed_deadline_optimistic")

        end = when + route_time + incident["service"]
        shifts = responder.get("shifts")
        if shifts is not None and not _is_within_shifts(float(when), float(end), shifts):
            errors.append("outside_shift")

        intervals = responder_intervals.setdefault(responder_id, [])
        if any(
            when < previous_end and end > previous_start
            for previous_start, previous_end in intervals
        ):
            errors.append("overlap")
        intervals.append((when, end))
        responder_locations[responder_id] = incident["location"]

    for inc_id, assigned_caps in dispatched_caps_by_incident.items():
        inc = incidents[inc_id]
        req = (
            set(inc["capabilities"])
            if "capabilities" in inc
            else ({inc["capability"]} if "capability" in inc else set())
        )
        if not req.issubset(assigned_caps):
            errors.append("capability")

    return errors


class PlanValidatorUnitTests(unittest.TestCase):
    def setUp(self) -> None:
        self.scenario = {
            "nodes": {"A", "B", "C"},
            "roads": {("A", "B"): 10.0, ("B", "C"): 10.0, ("A", "C"): 30.0},
            "blocked_roads": set(),
            "responders": {
                "R1": {
                    "location": "A",
                    "capabilities": {"medical"},
                    "available_at": 0,
                    "shifts": [(0.0, 200.0)],
                },
                "R2": {
                    "location": "B",
                    "capabilities": {"fire"},
                    "available_at": 0,
                    "shifts": [(0.0, 200.0)],
                },
                "R3": {
                    "location": "A",
                    "capabilities": {"medical"},
                    "available_at": 20,
                    "shifts": [(20.0, 200.0)],
                },
            },
            "incidents": {
                "I1": {
                    "location": "B",
                    "capabilities": {"medical"},
                    "known": 0,
                    "deadline": 100,
                    "service": 5,
                },
                "I2": {
                    "location": "C",
                    "capabilities": {"fire"},
                    "known": 5,
                    "deadline": 100,
                    "service": 5,
                },
                "I3": {
                    "location": "B",
                    "capabilities": {"medical"},
                    "known": 0,
                    "deadline": 100,
                    "service": 5,
                },
                "I4": {
                    "location": "B",
                    "capabilities": {"medical", "fire"},
                    "known": 0,
                    "deadline": 100,
                    "service": 5,
                },
            },
        }
        self.valid = {
            "responder_id": "R1",
            "incident_id": "I1",
            "path": ["A", "B"],
            "time": 0,
        }

    def assert_code(self, code: str, plan: Any) -> None:
        self.assertIn(code, validate_plan(plan, self.scenario))

    def test_valid_plan_passes(self) -> None:
        self.assertEqual(validate_plan([self.valid], self.scenario), [])

    def test_multiple_responders_can_serve_same_incident(self) -> None:
        multi = [
            {"responder_id": "R1", "incident_id": "I4", "path": ["A", "B"], "time": 0},
            {"responder_id": "R2", "incident_id": "I4", "path": ["B"], "time": 0},
        ]
        self.assertEqual(validate_plan(multi, self.scenario), [])

    def test_schema_requires_exact_assignment_fields(self) -> None:
        self.assert_code("schema", [{**self.valid, "extra": True}])
        self.assert_code("schema", {"not": "a list"})

    def test_unknown_responder_and_incident(self) -> None:
        self.assert_code(
            "unknown_responder", [{**self.valid, "responder_id": "missing"}]
        )
        self.assert_code(
            "unknown_incident", [{**self.valid, "incident_id": "missing"}]
        )

    def test_empty_route(self) -> None:
        self.assert_code("empty_path", [{**self.valid, "path": []}])

    def test_start_time_must_be_valid_and_nonnegative(self) -> None:
        self.assert_code("invalid_time", [{**self.valid, "time": -1}])
        self.assert_code("invalid_time", [{**self.valid, "time": "now"}])

    def test_responder_must_cover_all_required_capabilities(self) -> None:
        self.assert_code("capability", [{**self.valid, "responder_id": "R2"}])
        self.assert_code(
            "capability", [{**self.valid, "incident_id": "I4", "time": 0}]
        )

    def test_assignment_cannot_start_before_incident_is_known(self) -> None:
        plan = {
            **self.valid,
            "incident_id": "I2",
            "responder_id": "R2",
            "path": ["B", "C"],
            "time": 0,
        }
        self.assert_code("starts_before_known", [plan])

    def test_responder_must_be_available_and_in_shift(self) -> None:
        plan = {**self.valid, "responder_id": "R3", "time": 0}
        self.assert_code("responder_unavailable", [plan])
        self.scenario["responders"]["R1"]["shifts"] = [(0.0, 10.0)]
        self.assert_code("outside_shift", [self.valid])

    def test_route_origin_and_destination_must_match(self) -> None:
        self.assert_code("wrong_origin", [{**self.valid, "path": ["B"]}])
        self.assert_code("wrong_destination", [{**self.valid, "path": ["A", "C"]}])

    def test_every_route_edge_must_exist(self) -> None:
        self.assert_code("invalid_path", [{**self.valid, "path": ["A", "C", "B"]}])

    def test_route_must_not_use_blocked_road(self) -> None:
        self.scenario["blocked_roads"].add(("A", "B"))
        self.assert_code("blocked_road", [self.valid])

    def test_deadline_failures(self) -> None:
        plan = {**self.valid, "time": 95}
        self.scenario["incidents"]["I1"]["deadline"] = 100
        self.assert_code("missed_deadline_optimistic", [plan])

        self.scenario["incidents"]["I1"]["deadline"] = 20
        plan["time"] = 5
        self.assertEqual(validate_plan([plan], self.scenario), [])

    def test_same_responder_assignments_must_not_overlap(self) -> None:
        second = {
            "responder_id": "R1",
            "incident_id": "I3",
            "path": ["A", "B"],
            "time": 5,
        }
        self.assert_code("overlap", [self.valid, second])


class SimulatorIntegrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        build = subprocess.run(
            ["make", "-B"],
            cwd=ROOT,
            text=True,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=180,
            check=False,
        )
        if build.returncode != 0:
            raise AssertionError(
                f"Build failed (exit {build.returncode}):\n{build.stdout}"
            )
        cls.executable = ROOT / "run"

    def scenario_names(self) -> list[str]:
        if not SCENARIOS_DIR.is_dir():
            return []
        names = sorted(
            path.name
            for path in SCENARIOS_DIR.iterdir()
            if path.is_dir() and path.name.startswith("Scenario")
        )
        if ONLY_SCENARIO:
            return [name for name in names if name == ONLY_SCENARIO]
        if MAX_SCENARIOS > 0:
            return names[:MAX_SCENARIOS]
        return names

    def _source_bundle_for(self, scenario_name: str) -> dict[str, Path]:
        folder = SCENARIOS_DIR / scenario_name
        city_src = CITY_DIR if CITY_DIR is not None else folder
        return {
            "city_dir": city_src,
            "scenario_dir": folder,
            "incidents_csv": folder / "incidents.csv",
        }

    def test_city_and_scenario_files_exist(self) -> None:
        scenarios = self.scenario_names()
        self.assertTrue(
            scenarios, f"No Scenario* datasets were found under {SCENARIOS_DIR}"
        )
        for name in scenarios:
            with self.subTest(scenario=name):
                bundle = self._source_bundle_for(name)
                city_dir = bundle["city_dir"]
                for filename in CITY_INPUTS:
                    self.assertTrue(
                        (city_dir / filename).is_file(),
                        f"Missing {city_dir / filename}",
                    )
                self.assertTrue(
                    bundle["incidents_csv"].is_file(),
                    f"Missing {bundle['incidents_csv']}",
                )
                graph = json.loads(
                    (city_dir / "city_graph.json").read_text(encoding="utf-8")
                )
                self.assertTrue(graph.get("nodes"))
                node_ids = {node["id"] for node in graph["nodes"]}
                for road in graph["roads"]:
                    self.assertIn(road["from"], node_ids)
                    self.assertIn(road["to"], node_ids)
                for filename in ("road_probabilities.json", "traffic_probabilities.json"):
                    self.assertIsInstance(
                        json.loads((city_dir / filename).read_text(encoding="utf-8")),
                        dict,
                    )

    def _run_sim_in_temp(
        self, scenario_name: str, mode_flag: str
    ) -> tuple[list[Any], str, dict[str, Any]]:
        bundle = self._source_bundle_for(scenario_name)
        with tempfile.TemporaryDirectory(prefix="ai-er-test-") as temp:
            temp_path = Path(temp)
            temp_city = temp_path / "city"
            temp_scenario = temp_path / "scenario"
            shutil.copytree(bundle["city_dir"], temp_city)
            temp_scenario.mkdir(parents=True, exist_ok=True)
            shutil.copy2(bundle["incidents_csv"], temp_scenario / "incidents.csv")
            for extra in ("responders.csv", "shifts.csv"):
                src_extra = bundle["scenario_dir"] / extra
                if src_extra.is_file():
                    shutil.copy2(src_extra, temp_scenario / extra)

            for weight_name in ("q_weights.txt", "q_weigths.txt"):
                src_weights = ROOT / weight_name
                if src_weights.is_file():
                    shutil.copy2(src_weights, temp_path / weight_name)

            if CITY_DIR is not None:
                cmd = [
                    str(self.executable),
                    str(temp_city),
                    str(temp_scenario / "incidents.csv"),
                    mode_flag,
                ]
            else:
                cmd = [str(self.executable), str(temp_scenario)]

            try:
                result = subprocess.run(
                    cmd,
                    cwd=temp_path,
                    text=True,
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    timeout=SIM_TIMEOUT,
                    check=False,
                )
            except subprocess.TimeoutExpired as exc:
                self.fail(
                    f"{scenario_name} (mode={mode_flag}) timed out after {SIM_TIMEOUT}s.\n"
                    f"Command: {' '.join(cmd)}\n"
                    f"Partial stdout:\n{exc.stdout or ''}\n"
                    f"Partial stderr:\n{exc.stderr or ''}"
                )

            self.assertEqual(
                result.returncode,
                0,
                f"{scenario_name} (mode={mode_flag}) failed.\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}",
            )
            docs = temp_path / "Documentation"
            plan_path, stats_path = docs / "plan.json", docs / "statistics.txt"
            self.assertTrue(
                plan_path.is_file(), f"{scenario_name} did not create plan.json"
            )
            self.assertTrue(
                stats_path.is_file(), f"{scenario_name} did not create statistics.txt"
            )

            plan = json.loads(plan_path.read_text(encoding="utf-8"))
            graph = json.loads(
                (temp_city / "city_graph.json").read_text(encoding="utf-8")
            )
            scenario_data = self._scenario_data(temp_city, temp_scenario, graph)
            stats = stats_path.read_text(encoding="utf-8")
            return plan, stats, scenario_data

    def test_each_scenario_produces_valid_plan_and_statistics(self) -> None:
        scenarios = self.scenario_names()
        self.assertTrue(
            scenarios, f"No Scenario* datasets were found under {SCENARIOS_DIR}"
        )
        modes = ("0", "1") if RUN_BOTH_MODES else ("0",)
        for mode_flag in modes:
            for name in scenarios:
                with self.subTest(scenario=name, mode=mode_flag):
                    plan, stats, scenario_data = self._run_sim_in_temp(
                        name, mode_flag
                    )
                    self.assertIsInstance(plan, list)
                    self.assertIn("System statistics:", stats)
                    count = re.search(r"\* (\d+) incidents handled", stats)
                    self.assertIsNotNone(count, "Statistics omit handled incident count")
                    unique_incidents = {item["incident_id"] for item in plan}
                    self.assertLessEqual(
                        int(count.group(1)),
                        len(unique_incidents) + len(scenario_data["incidents"]),
                    )
                    self.assertRegex(stats, r"\* \d+ responders used")
                    self.assertRegex(stats, r"\* Average response time: [\d.eE+-]+s")
                    self.assertRegex(stats, r"\* Deadlines met: [\d.]+%")

    @staticmethod
    def _scenario_data(
        city_dir: Path, scenario_dir: Path, graph: dict[str, Any]
    ) -> dict[str, Any]:
        responders_csv = (
            scenario_dir / "responders.csv"
            if (scenario_dir / "responders.csv").is_file()
            else city_dir / "responders.csv"
        )
        shifts_by_responder: dict[str, list[tuple[float, float]]] = {}
        shifts_csv = (
            scenario_dir / "shifts.csv"
            if (scenario_dir / "shifts.csv").is_file()
            else city_dir / "shifts.csv"
        )
        if shifts_csv.is_file():
            with shifts_csv.open(newline="", encoding="utf-8") as source:
                for row in csv.DictReader(source):
                    rid = (row.get("responder_id") or "").strip()
                    if not rid:
                        continue
                    shifts_by_responder.setdefault(rid, []).append(
                        (float(row["shift_start"]), float(row["shift_end"]))
                    )

        with responders_csv.open(newline="", encoding="utf-8") as source:
            responders = {
                row["responder_id"]: {
                    "location": row["start_location"],
                    "capabilities": {
                        cap.strip()
                        for cap in row["capabilities"].split(";")
                        if cap.strip()
                    },
                    "available_at": (
                        float(row["time_until_available"])
                        if row.get("availability") == "Busy"
                        else 0.0
                    ),
                    "shifts": shifts_by_responder.get(row["responder_id"]),
                }
                for row in csv.DictReader(source)
                if row.get("responder_id")
            }

        with (scenario_dir / "incidents.csv").open(
            newline="", encoding="utf-8"
        ) as source:
            incidents = {
                row["incident_id"]: {
                    "location": row["location"],
                    "capabilities": {
                        cap.strip()
                        for cap in row["required_capability"].split(";")
                        if cap.strip()
                    },
                    "known": float(row["timestamp"]),
                    "deadline": float(row["deadline"]),
                    "service": float(row["time_required"]),
                }
                for row in csv.DictReader(source)
                if row.get("incident_id")
            }

        roads = {
            (road["from"], road["to"]): float(road["distance"]) / float(road["speed"])
            for road in graph["roads"]
        }
        return {
            "nodes": {node["id"] for node in graph["nodes"]},
            "roads": roads,
            "responders": responders,
            "incidents": incidents,
            "blocked_roads": set(),
        }


class LauncherTests(unittest.TestCase):
    def test_run_py_shows_usage_when_scenario_is_omitted(self) -> None:
        if not (ROOT / "run.py").is_file():
            self.skipTest("run.py not present")
        result = subprocess.run(
            [sys.executable, str(ROOT / "run.py")],
            cwd=ROOT,
            text=True,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=10,
            check=False,
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("Usage:", result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=1)