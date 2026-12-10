import os
import re
import subprocess
import sys


def scenario_sort_key(name: str) -> tuple[int, str]:
    match = re.search(r"(\d+)$", name)
    return (int(match.group(1)) if match else 10**9, name)


def main() -> None:
    if len(sys.argv) < 3:
        print("Usage: python3 run.py <city_dir> <scenarios_dir> [use_dl: 0|1|baseline|dl]")
        sys.exit(1)

    city_dir = sys.argv[1]
    scenarios_dir = sys.argv[2]
    use_dl = sys.argv[3] if len(sys.argv) >= 4 else "1"

    subprocess.run(["make"], check=True)

    scenario_folders = sorted(
        (
            d for d in os.listdir(scenarios_dir)
            if re.match(r"^Scenario\d+$", d) and os.path.isdir(os.path.join(scenarios_dir, d))
        ),
        key=scenario_sort_key,
    )

    print(f"Found {len(scenario_folders)} scenarios in {scenarios_dir}")

    for idx, folder in enumerate(scenario_folders, start=1):
        incidents_csv = os.path.join(scenarios_dir, folder, "incidents.csv")
        print(f"\n[{idx}/{len(scenario_folders)}] {folder} -> {incidents_csv}")
        res = subprocess.run(["./run", city_dir, incidents_csv, use_dl])
        if res.returncode != 0:
            print(f"WARNING: {folder} exited with code {res.returncode}, continuing...")


if __name__ == "__main__":
    main()