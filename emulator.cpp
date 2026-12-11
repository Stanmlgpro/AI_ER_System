#include "emulator.h"
#include <iostream>
#include <algorithm>
#include <limits>
#include <cmath>
#include <unordered_set>
#include "documentor.h"

Emulator::Emulator(Documentor& documentor, CityGraph* city_, const std::vector<Incident>& incidents_, const std::vector<Responder>& responders_) : documentor(documentor), city(city_), incidents(incidents_), responders(responders_) {
    std::vector<std::string> candidate_nodes;
    for (const auto& pair : city_->nodes) {
        candidate_nodes.push_back(pair.first);
    }
    q_learner = Q_learner(candidate_nodes, false);
}

int get_priority_weight(IncidentPriorityLevel priority) {
    switch (priority) {
        case IncidentPriorityLevel::CRITICAL: return 0; // Highest priority
        case IncidentPriorityLevel::HIGH:     return 1;
        case IncidentPriorityLevel::MEDIUM:   return 2;
        case IncidentPriorityLevel::LOW:      return 3; // Lowest priority
        default:                              return 4;
    }
}

void Emulator::handle_new_incidents(int current_time) {
    for (auto it = incidents.begin(); it != incidents.end(); ) {
        if (it->timestamp <= current_time) {
            recent_incident_locations.push_back(it->location);
            if (recent_incident_locations.size() > kMaxRecentIncidents) {
                recent_incident_locations.pop_front();
            }
            unresolved_incidents.push_back(*it);
            it = incidents.erase(it);
        } else {
            ++it;
        }
    }
}

void Emulator::sort_incidents() {
    std::sort(unresolved_incidents.begin(), unresolved_incidents.end(), [](const Incident& a, const Incident& b) {
        if (a.deadline != b.deadline) {
            return a.deadline < b.deadline; // Primary: Earlier deadline goes first
        }
        int weight_a = get_priority_weight(a.priority);
        int weight_b = get_priority_weight(b.priority);
        return weight_a < weight_b; // Tie-breaker: Higher priority (lower weight) goes first
    });
}

void Emulator::handle_unresolved_incidents(int current_time) {
    std::vector<Responder> available_now;
    for (auto& responder : responders) {
        if (responder.availability == AvailabilityStatus::AVAILABLE) {
            available_now.push_back(responder);
        }
    }

    for (auto it = unresolved_incidents.begin(); it != unresolved_incidents.end();) {
        if (current_time > it->deadline) {
            // std::cout << "Incident " << it->incident_id << " missed its deadline at time " << current_time << std::endl;
            it = unresolved_incidents.erase(it); // Remove from unresolved since it's too late
            continue;
        }
        Incident& incident = *it;
        bool assigned = false;

        assigned = find_responder_for_incident(incident, available_now, current_time);
                  
        if (assigned) {
            // std::cout << "Incident " << incident.incident_id << " handled at time " << current_time << std::endl;
            it = unresolved_incidents.erase(it); // Successfully handled and removed from queue
        } else {
            ++it; // Keep in unresolved to try again next tick
        }
    }
}

namespace {

double shortest_travel_time(
    const CityGraph& city,
    const std::string& from_id,
    const std::string& to_id) {
    if (from_id == to_id) {
        return 0.0;
    }

    std::vector<Node> path = A_star(city, from_id, to_id);
    if (path.size() < 2) {
        return std::numeric_limits<double>::infinity();
    }

    double total = 0.0;
    for (size_t i = 0; i + 1 < path.size(); ++i) {
        const auto adj_it = city.adj_list.find(path[i].id);
        if (adj_it == city.adj_list.end()) {
            return std::numeric_limits<double>::infinity();
        }
        const auto& roads = adj_it->second;
        auto road_it = std::find_if(roads.begin(), roads.end(), [&](const Road& r) {
            return r.to_node == path[i + 1].id;
        });
        if (road_it == roads.end()) {
            return std::numeric_limits<double>::infinity();
        }
        total += road_it->get_travel_time();
    }
    return total;
}

}  // namespace

double Emulator::calculate_end_reward(const Responder& responder, const PendingTransition& pending, int current_time) const {
    (void)responder;
    (void)current_time;
    if (!pending.active || recent_incident_locations.empty()) {
        return 0.0;
    }

    const std::string& location = pending.chosen_location;
    double proximity_sum = 0.0;
    std::size_t count = 0;

    // Characteristic travel time (in simulation seconds): ~2 min gives ~0.5 proximity before scaling
    constexpr double kTau = 120.0;
    constexpr double kArrivalScale = 1.5;

    for (const auto& recent_loc : recent_incident_locations) {
        double travel_time = shortest_travel_time(*city, location, recent_loc);
        if (std::isfinite(travel_time) && travel_time >= 0.0) {
            // Smooth decay over kTau:
            // Option A (rational): 1.0 / (1.0 + travel_time / kTau)
            // Option B (exponential): std::exp(-travel_time / kTau)
            proximity_sum += 1.0 / (1.0 + travel_time / kTau);
            ++count;
        }
    }

    if (count == 0) {
        return 0.0;
    }

    return kArrivalScale * (proximity_sum / static_cast<double>(count));
}

void Emulator::handle_prepositioning(int current_time) {
    if (!use_dl) {
        return;
    }
    if (recent_incident_locations.size() < kMaxRecentIncidents) {
        return;
    }
    for (auto& responder : responders) {
        PendingTransition& pending = pending_transitions[responder.responder_id];

        if (pending.active && responder.availability == AvailabilityStatus::AVAILABLE) {
            // std::cout << "End reward for responder " << responder.responder_id << ": "
            //           << calculate_end_reward(responder, pending, current_time) << std::endl;
            q_learner.update(
                responder,
                pending,
                calculate_end_reward(responder, pending, current_time),
                responder.start_location,
                current_time,
                *city,
                recent_incident_locations,
                false);
        }

        if (responder.availability == AvailabilityStatus::AVAILABLE) {
            const std::string prev_loc = responder.start_location;
            const std::string target = q_learner.choose_action(
                responder, current_time, *city, pending, recent_incident_locations);

            if (target == prev_loc) {
                const double end_reward = calculate_end_reward(responder, pending, current_time);
                // std::cout << "End reward for responder " << responder.responder_id << ": "
                //         << end_reward << std::endl;
                q_learner.update(
                    responder,
                    pending,
                    end_reward,
                    responder.start_location,
                    current_time,
                    *city,
                    recent_incident_locations,
                    false);
            } else {
                const double move_time = shortest_travel_time(*city, prev_loc, target);
                if (std::isfinite(move_time) && move_time >= 0.0 &&
                    responder.able_to_respond(move_time, current_time)) {
                    responder.move_to(target);
                    const int busy_ticks = static_cast<int>(move_time);
                    if (busy_ticks > 0) {
                        responder.availability = AvailabilityStatus::BUSY;
                        responder.time_until_available = busy_ticks;
                    }
                } else {
                    pending.active = false;
                    pending.reward_acc = 0.0;
                }
            }
        }
    }
}

void Emulator::run_tick(int current_time) {
    // std::cout << "Running tick at time: " << current_time << std::endl;
    // 1. Move incidents whose timestamp has arrived into unresolved_incidents ONCE
    handle_new_incidents(current_time);

    // 2. Sort unresolved incidents by Priority (highest first) and Deadline (earliest first)
    sort_incidents();

    // 3. Decrement busy responders and make them available/ unavailable based on their shift times
    for (auto& responder : responders) {
        responder.update_availability(current_time); // Decrement by 1 tick
    }

    // 4. Process unresolved incidents
    handle_unresolved_incidents(current_time);

    // 5. Process responder movements if deep learning is enabled
    handle_prepositioning(current_time);
}

bool Emulator::find_responder_for_incident(Incident& incident, std::vector<Responder>& available_responders, int current_time) {
    if (incident.required_capabilities.empty() || available_responders.empty()) {
        return false;
    }

    if (static_cast<double>(current_time) > incident.deadline) {
        if (not use_dl) {
            return false;
        }
        // punish for missed deadlines
        constexpr double kDeadlineMissPenalty = 0.5;
        for (const auto& responder : responders) {
            auto pending_it = pending_transitions.find(responder.responder_id);
            if (pending_it == pending_transitions.end()) {
                continue;
            }

            PendingTransition& pending = pending_it->second;
            if (!pending.active) {
                continue;
            }

            const bool has_capability = std::any_of(
                incident.required_capabilities.begin(),
                incident.required_capabilities.end(),
                [&](const auto& cap) {
                    return std::find(responder.capabilities.begin(), responder.capabilities.end(), cap) != responder.capabilities.end();
                });
            if (!has_capability) {
                continue;
            }

            const double travel_time = shortest_travel_time(*city, responder.start_location, incident.location);
            if (!std::isfinite(travel_time) || travel_time < 0.0) {
                continue;
            }

            const bool reachable_before_deadline =
                responder.able_to_respond(travel_time, current_time) &&
                (static_cast<double>(current_time) + travel_time <= static_cast<double>(incident.deadline));

            if (reachable_before_deadline) {
                q_learner.add_reward(pending, -kDeadlineMissPenalty);
            }
        }
    }

    std::unordered_set<std::string> needed_caps(
        incident.required_capabilities.begin(),
        incident.required_capabilities.end()
    );

    // Keep only available responders who have at least one needed capability
    std::vector<size_t> candidate_indices;
    candidate_indices.reserve(available_responders.size());

    for (size_t idx = 0; idx < available_responders.size(); ++idx) {
        const auto& resp = available_responders[idx];
        for (const auto& cap : resp.capabilities) {
            if (needed_caps.find(cap) != needed_caps.end()) {
                candidate_indices.push_back(idx);
                break;
            }
        }
    }

    if (candidate_indices.empty()) {
        return false;
    }

    struct CachedRoute {
        double travel_time;
        std::vector<std::string> path_ids;
        bool valid;
    };

    // Cache A* travel time and path per starting node
    std::unordered_map<std::string, CachedRoute> route_cache;
    route_cache.reserve(candidate_indices.size());

    auto get_route = [&](const std::string& start_loc) -> const CachedRoute& {
        auto cache_it = route_cache.find(start_loc);
        if (cache_it != route_cache.end()) {
            return cache_it->second;
        }

        CachedRoute result{std::numeric_limits<double>::infinity(), {}, false};
        std::vector<Node> path = A_star(*city, start_loc, incident.location);
        if (path.empty()) {
            return route_cache.emplace(start_loc, std::move(result)).first->second;
        }

        double travel_time = 0.0;
        std::vector<std::string> path_ids;
        path_ids.reserve(path.size());

        for (size_t i = 0; i + 1 < path.size(); ++i) {
            const auto& from_node = path[i];
            const auto& to_node = path[i + 1];
            path_ids.push_back(from_node.id);

            const auto& roads = city->adj_list.at(from_node.id);
            auto road_it = std::find_if(roads.begin(), roads.end(), [&](const Road& road) {
                return road.to_node == to_node.id;
            });
            if (road_it != roads.end()) {
                travel_time += road_it->get_travel_time();
            } else {
                return route_cache.emplace(start_loc, std::move(result)).first->second;
            }
        }

        path_ids.push_back(path.back().id);

        if (static_cast<double>(current_time) + travel_time <= incident.deadline) {
            result.travel_time = travel_time;
            result.path_ids = std::move(path_ids);
            result.valid = true;
        }

        return route_cache.emplace(start_loc, std::move(result)).first->second;
    };

    std::unordered_map<std::string, size_t> responder_index_map;
    responder_index_map.reserve(responders.size());
    for (size_t i = 0; i < responders.size(); ++i) {
        responder_index_map[responders[i].responder_id] = i;
    }

    // Same candidate can win multiple capabilities; store unique indices in selected_avail_indices
    std::vector<size_t> selected_avail_indices;
    selected_avail_indices.reserve(needed_caps.size());

    for (const auto& req_cap : incident.required_capabilities) {
        size_t best_avail_idx = available_responders.size();
        double best_time = std::numeric_limits<double>::infinity();

        for (size_t avail_idx : candidate_indices) {
            const auto& resp = available_responders[avail_idx];
            if (std::find(resp.capabilities.begin(), resp.capabilities.end(), req_cap) == resp.capabilities.end()) {
                continue;
            }

            const CachedRoute& route = get_route(resp.start_location);
            if (!route.valid) {
                continue;
            }
            if (!(resp.able_to_respond(route.travel_time + incident.time_required, current_time))) {
                continue;
            }

            if (route.travel_time < best_time) {
                best_time = route.travel_time;
                best_avail_idx = avail_idx;
            }
        }

        if (best_avail_idx == available_responders.size()) {
            return false;
        }

        if (std::find(selected_avail_indices.begin(), selected_avail_indices.end(), best_avail_idx)
            == selected_avail_indices.end()) {
            selected_avail_indices.push_back(best_avail_idx);
        }
    }

    tick_document doc;
    doc.assignments.reserve(selected_avail_indices.size());

    for (size_t avail_idx : selected_avail_indices) {
        const auto& avail_resp = available_responders[avail_idx];
        const CachedRoute& route = get_route(avail_resp.start_location);

        auto map_it = responder_index_map.find(avail_resp.responder_id);
        if (map_it == responder_index_map.end()) {
            return false;
        }

        Responder& master_resp = responders[map_it->second];
        master_resp.availability = AvailabilityStatus::BUSY;
        master_resp.time_until_available = static_cast<int>(route.travel_time + incident.time_required);
        master_resp.move_to(incident.location);

        documentor.document_response(route.travel_time);

        Assignment assignment;
        assignment.responder_id = avail_resp.responder_id;
        assignment.incident_id = incident.incident_id;
        assignment.path = route.path_ids;
        assignment.time = current_time;
        doc.assignments.push_back(std::move(assignment));
    }

    documentor.document(doc, current_time);

    std::unordered_set<std::string> assigned_ids;
    assigned_ids.reserve(selected_avail_indices.size());
    for (size_t avail_idx : selected_avail_indices) {
        assigned_ids.insert(available_responders[avail_idx].responder_id);
    }

    size_t i = 0;
    while (i < available_responders.size()) {
        if (assigned_ids.find(available_responders[i].responder_id) != assigned_ids.end()) {
            available_responders[i] = std::move(available_responders.back());
            available_responders.pop_back();
        } else {
            ++i;
        }
    }

    return true;
}

bool Emulator::check_end_conditions() const {
    bool any_busy = false;

    for (const auto& responder : responders) {
        bool is_wandering = false;
        auto pending_it = pending_transitions.find(responder.responder_id);
        if (pending_it != pending_transitions.end()) {
            is_wandering = pending_it->second.active;
        }
        if (responder.availability == AvailabilityStatus::BUSY && !is_wandering) {
            any_busy = true;
            break;
        }
    }

    bool all_done_working = !any_busy;

    if (all_done_working && incidents.empty() && unresolved_incidents.empty()) {
        return true;
    }
    std::vector<Responder> available_responders;
    for (const auto& responder : responders) {
        if (responder.availability == AvailabilityStatus::AVAILABLE) {
            available_responders.push_back(responder);
        }
    }
    // std::cout << "End conditions not met: "
    //           << "All responders done: " << available_responders.size()
    //           << ", Future incidents left: " << incidents.size()
    //           << ", Unresolved incidents left: " << unresolved_incidents.size()
    //           << std::endl;

    return false;
}

void Emulator::set_use_dl(bool use_dl_) { 
    use_dl = use_dl_; 
}

Emulator::~Emulator() = default;