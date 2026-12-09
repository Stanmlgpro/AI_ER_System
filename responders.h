#ifndef RESPONDERS_H
#define RESPONDERS_H

#include <string>
#include <vector>
#include "enums.h"
#include "city_graph.h"

struct Responder {
    std::string responder_id;
    ResponderType type;
    std::string start_location;
    std::vector<std::string> capabilities;
    AvailabilityStatus availability;
    double time_until_available;
    std::vector<std::pair<int, int>> shifts;

    void move_to(const std::string& new_location);

    void update_availability(int current_time);

    bool able_to_respond(double travel_time, double incident_time_required, int current_time) const;

    void update_location(int current_time, const CityGraph& city, bool use_dl);
};

std::vector<Responder> load_responders(const std::string& filepath, const std::string& shifts_filepath);

#endif // RESPONDERS_H