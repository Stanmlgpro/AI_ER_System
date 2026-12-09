import subprocess
import sys


def main() -> None:
    if len(sys.argv) < 3:
        print("Usage: python3 run.py <city_dir> <incidents_csv> [use_dl: 0|1|baseline|dl]")
        sys.exit(1)

    city_dir = sys.argv[1]
    incidents_csv = sys.argv[2]
    use_dl = sys.argv[3] if len(sys.argv) >= 4 else "0"

    subprocess.run(["make"], check=True)
    subprocess.run(["./run", city_dir, incidents_csv, use_dl], check=True)


if __name__ == "__main__":
    main()