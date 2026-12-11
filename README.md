# AI Emergency Response Simulation System
# (Assignment 1)
A modular, time-stepped C++ simulation system designed to handle emergency response dispatch under dynamic city conditions. It incorporates Bayesian inference for physical road states and Hidden Markov Models (HMM) for real-time traffic volume forecasting, utilizing A* pathfinding to route emergency vehicles efficiently.

## Features

* **Bayesian Road Evaluation:** Dynamically assesses road status (`Open`, `Congested`, `Blocked`) based on weather and field reports.
* **HMM Traffic Inference:** Computes traffic volume state sequences (`Low`, `Medium`, `High`) using historical observations and the HMM Forward Algorithm.
* **Intelligent Dispatch Engine:** Prioritizes incoming emergency incidents by deadline and priority level, matching them with capable responders.
* **Automated Runner:** Python wrapper script to manage compilation (`make`) and scenario execution.

## Requirements

* C++17 compatible compiler (GCC/Clang)
* Python 3

## Project Structure

* C++ source files (`Emulator`, `RoadEvaluator`, `CityGraph`, `Documentor`, etc.)
* `Scenarios/` - Scenario-specific configuration files (`city_graph.json`, `incidents.csv`, `responders.csv`, probability JSONs, and traffic observations)
* `Documentation/` - Generated simulation logs (`plan.json` and `statistics.txt`)
* `run.py` - Python automation script
* `test.py` - Python test script

## Usage

Run the simulation for a specific scenario directory using the Python script:

```bash
python3 run.py Scenarios/Scenario1
```

This command automatically triggers `make` to build the project and runs the compiled binary with the specified scenario path.


Run the tests using the Python script:

```bash
python3 tests.py
```

## Output

Simulation results and dispatch plans are exported directly to the `Documentation/` directory:
* `Documentation/plan.json`: Detailed timeline of responder assignments and routing paths.
* `Documentation/statistics.txt`: Summary performance and execution statistics.

# (Assignment 2)

Most things stay true, this added a RL element to the moving of responders when they are not fixing an incident.
Changes were made to the run command, and a train.py is included.

## Usage

Run the simulation for a specific scenario directory using the Python script:

```bash
python3 run.py Assignment_2_Emergency_Response/city Assignment_2_Emergency_Response/Scenarios/Scenario1/incidents.csv 1
```

This command automatically triggers `make` to build the project and runs the compiled binary with the specified scenario path.
The last '1' indicates the usage of the DL element, a '0' turns this off.
When including the DL model mutation can be turned of by constructing the Q_learner object on line 14 of emulator.cpp using a false bool instead of true

The current frozen weights can be found in q_weights.txt
please note that running the DL model with learning/mutation will override this file.

Run the training using the Python script:

```bash
python3 train.py Assignment_2_Emergency_Response/city Assignment_2_Emergency_Response/Scenarios 1
```

Run the tests using the Python script:

```bash
python3 test2.py
```

## Output

Simulation results and dispatch plans are exported directly to the `Documentation/` directory:
* `Documentation/plan.json`: Detailed timeline of responder assignments and routing paths.
* `Documentation/statistics.txt`: Summary performance and execution statistics.
Weight output is exported to `q_weights.txt`

## Seeding

The scenarios were generated using:

```bash
python3 incident_generator.py --seed 69 --training 24 --output Scenarios --overwrite
```