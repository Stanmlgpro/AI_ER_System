#include "responders.h"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Helper to split capability strings separated by semicolons
static std::vector<std::string> split_capabilities(const std::string& str) {
    std::vector<std::string> result;
    std::stringstream ss(str);
    std::string item;
    while (std::getline(ss, item, ';')) {
        if (!item.empty()) {
            result.push_back(item);
        }
    }
    return result;
}

// Helper to map string to ResponderType enum
static ResponderType parse_responder_type(const std::string& str) {
    if (str == "FireTruck") return ResponderType::FIRE;
    if (str == "Ambulance") return ResponderType::AMBULANCE;
    if (str == "PoliceUnit") return ResponderType::POLICE;
    throw std::runtime_error("Unknown responder type: " + str);
}

// Helper to map string to AvailabilityStatus enum
static AvailabilityStatus parse_availability(const std::string& str) {
    if (str == "Available") return AvailabilityStatus::AVAILABLE;
    if (str == "Busy") return AvailabilityStatus::BUSY;
    if (str == "OffDuty") return AvailabilityStatus::OFF_DUTY;
    throw std::runtime_error("Unknown availability status: " + str);
}

std::unordered_map<std::string, std::vector<std::pair<int, int>>> load_shifts(const std::string& shifts_filepath) {
    std::unordered_map<std::string, std::vector<std::pair<int, int>>> shifts_by_id;
    if (shifts_filepath.empty()) {
        return shifts_by_id;
    }

    std::ifstream file(shifts_filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open shifts file: " + shifts_filepath);
    }

    std::string line;
    // Skip header line: responder_id,shift_start,shift_end
    if (!std::getline(file, line)) {
        return shifts_by_id;
    }

    while (std::getline(file, line)) {
        if (line.empty()) continue;

        std::stringstream ss(line);
        std::string responder_id, start_str, end_str;

        if (std::getline(ss, responder_id, ',') &&
            std::getline(ss, start_str, ',') &&
            std::getline(ss, end_str, ',')) {
            shifts_by_id[responder_id].emplace_back(std::stoi(start_str), std::stoi(end_str));
        }
    }

    return shifts_by_id;
}

std::vector<Responder> load_responders(const std::string& filepath, const std::string& shifts_filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open responders file: " + filepath);
    }

    const auto shifts_by_id = load_shifts(shifts_filepath);

    std::vector<Responder> responders;
    std::string line;

    // Skip header line
    if (!std::getline(file, line)) {
        return responders;
    }

    while (std::getline(file, line)) {
        if (line.empty()) continue;

        std::stringstream ss(line);
        std::string segment;
        Responder resp;
        std::string type_str, avail_str;

        // Parse fields in order: responder_id, type, start_location, capabilities, availability, time_until_available
        if (std::getline(ss, resp.responder_id, ',') &&
            std::getline(ss, type_str, ',') &&
            std::getline(ss, resp.start_location, ',') &&
            std::getline(ss, segment, ',')) {

            resp.type = parse_responder_type(type_str);
            resp.capabilities = split_capabilities(segment);

            if (std::getline(ss, avail_str, ',') &&
                std::getline(ss, segment, ',')) {
                resp.availability = parse_availability(avail_str);
                resp.time_until_available = std::stod(segment) + 1; // Adjust for tick-zero decrement

                auto it = shifts_by_id.find(resp.responder_id);
                if (it != shifts_by_id.end()) {
                    resp.shifts = it->second;
                }

                responders.push_back(resp);
            }
        }
    }

    return responders;
}

void Responder::update_availability(int current_time) {
    if (availability == AvailabilityStatus::BUSY) {
        if (time_until_available > 0) {
            time_until_available -= 1; // Decrement by 1 tick
        }
        if (time_until_available > 0) {
            return; // Still busy
        }
    }

    bool in_shift = false;
    for (const auto& shift : shifts) {
        if (shift.first <= current_time && current_time <= shift.second) {
            in_shift = true;
            break;
        }
    }

    if (in_shift) {
        if (availability == AvailabilityStatus::OFF_DUTY || availability == AvailabilityStatus::BUSY) {
            availability = AvailabilityStatus::AVAILABLE;
        }
    } else {
        if (availability == AvailabilityStatus::AVAILABLE || availability == AvailabilityStatus::BUSY) {
            availability = AvailabilityStatus::OFF_DUTY;
        }
    }
}

bool Responder::able_to_respond(double travel_time, double incident_time_required, int current_time) const {
    double total_time_needed = travel_time + incident_time_required;
    double current_end_shift_time = 0;
    for (const auto& shift : shifts) {
        if (current_time >= shift.first && current_time <= shift.second) {
            current_end_shift_time = shift.second;
            break;
        }
    }
    // Check if the responder can finish the incident before the end of their shift
    if (current_time + total_time_needed <= current_end_shift_time) {
        return true;
    }
    return false;
}

void Responder::move_to(const std::string& new_location) {
    start_location = new_location;
}

void Responder::update_location(int current_time, const CityGraph& city, bool use_dl) {
    if (use_dl) {
        // Placeholder for DL-based movement logic
        // For now, we can assume the responder moves to a new location based on some DL model
        // This is a stub and should be replaced with actual DL inference logic
        // Example: start_location = dl_model.predict_next_location(responder_id, current_time);
    }
}