#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "responders.h"
#include "incidents.h"
#include "city_graph.h"
#include "road_evaluator.h"
#include "emulator.h"
#include "documentor.h"

namespace {

std::string ensure_trailing_slash(std::string path) {
    if (!path.empty() && path.back() != '/' && path.back() != '\\') {
        path += '/';
    }
    return path;
}

bool parse_use_dl(const std::string& arg) {
    if (arg == "1" || arg == "true" || arg == "TRUE" || arg == "dl" || arg == "--dl") {
        return true;
    }
    if (arg == "0" || arg == "false" || arg == "FALSE" || arg == "baseline" || arg == "--baseline") {
        return false;
    }
    std::cerr << "Warning: unrecognized mode '" << arg << "', defaulting to baseline (false).\n";
    return false;
}

void print_usage(const char* prog_name) {
    std::cerr << "Usage: " << prog_name
              << " <city_dir> <incidents_csv> [use_dl: 0|1|baseline|dl]\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 1;
    }

    const std::string city_dir = ensure_trailing_slash(argv[1]);
    const std::string incidents_csv = argv[2];
    const bool use_dl = (argc >= 4) ? parse_use_dl(argv[3]) : false;

    // 1. Load fixed city, responder, and road-model data from the shared directory
    CityGraph city = load_city_graph(city_dir + "city_graph.json");
    std::vector<Responder> responders = load_responders(city_dir + "responders.csv");
    // If your loader/emulator reads shifts separately:
    // auto shifts = load_shifts(city_dir + "shifts.csv");

    RoadEvaluator evaluator;
    evaluator.load_configurations(
        city_dir + "road_probabilities.json",
        city_dir + "traffic_probabilities.json",
        city_dir + "observed_traffic.csv",
        city_dir + "road_reports.csv"
    );

    // 2. Load the generated incident stream for this specific scenario day
    std::vector<Incident> incidents = load_incidents(incidents_csv);

    // 3. Initialize emulator with the baseline vs. DL toggle
    Documentor documentor(incidents.size());
    Emulator emulator(documentor, &city, incidents, responders);
    emulator.set_use_dl(use_dl);

    // 4. Run simulation ticks
    int t = 0;
    evaluator.update_city_road_states(city);

    while (true) {
        const int current_time = t;

        if (emulator.check_end_conditions()) {
            break;
        }

        evaluator.update_city_traffic_states(city, current_time);
        emulator.run_tick(current_time);
        std::cout << "t=" << current_time
          << " end=" << emulator.check_end_conditions() << std::endl;
        ++t;
    }

    documentor.generate_documentation();
    return 0;
}