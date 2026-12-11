#include "Q_learner.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <iostream>

// Adjust these two includes to match your project's exact header names
#include "city_graph.h"
#include "responders.h"

// Inside Q_learner (assuming weights_ is std::vector<double> of size 4)
#include <fstream>
#include <iostream>

bool Q_learner::save_weights(const std::string& path) const {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        std::cerr << "Failed to open weights file for writing: " << path << '\n';
        return false;
    }

    for (std::size_t i = 0; i < weights_.size(); ++i) {
        if (i > 0) {
            out << ' ';
        }
        out << weights_[i];
    }
    out << '\n';
    return out.good();
}

bool Q_learner::load_weights(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        return false; // Normal on first run before a weights file exists
    }

    std::vector<double> loaded;
    double value = 0.0;
    while (in >> value) {
        loaded.push_back(value);
    }

    if (loaded.size() != weights_.size()) {
        std::cerr << "Weight count mismatch in " << path
                  << " (expected " << weights_.size()
                  << ", got " << loaded.size() << ")\n";
        return false;
    }

    weights_ = std::move(loaded);
    return true;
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

Q_learner::Q_learner(
    std::vector<std::string> candidate_nodes,
    bool learning_enabled,
    double alpha,
    double gamma,
    double epsilon) 
    : candidate_nodes_(std::move(candidate_nodes)),
      learning_enabled_(learning_enabled),
      alpha_(alpha),
      gamma_(gamma),
      epsilon_(epsilon) {
    load_weights("q_weights.txt");
}

std::vector<double> Q_learner::features_for(
    const Responder& responder,
    const std::string& candidate_node,
    int current_time,
    const CityGraph& city,
    std::deque<std::string>& recent_incident_locations) const {
    double f_stay = (candidate_node == responder.start_location) ? 1.0 : 0.0;

    double travel = shortest_travel_time(city, responder.start_location, candidate_node);
    double f_inv_travel = std::isfinite(travel) ? (1.0 / (1.0 + travel)) : 0.0;

    double f_degree = 0.0;
    const auto adj_it = city.adj_list.find(candidate_node);
    if (adj_it != city.adj_list.end()) {
        f_degree = static_cast<double>(adj_it->second.size()) / 10.0;
    }

    double f_recent_proximity = 0.0;
    if (!recent_incident_locations.empty()) {
        double prox_sum = 0.0;
        size_t count = 0;
        for (const auto& inc_loc : recent_incident_locations) {
            if (city.adj_list.find(inc_loc) == city.adj_list.end() &&
                city.nodes.find(inc_loc) == city.nodes.end()) {
                continue;
            }
            double d_inc = shortest_travel_time(city, candidate_node, inc_loc);
            if (std::isfinite(d_inc)) {
                prox_sum += 1.0 / (1.0 + d_inc);
                ++count;
            }
        }
        if (count > 0) {
            f_recent_proximity = prox_sum / static_cast<double>(count);
        }
    }

    return {f_stay, f_inv_travel, f_degree, f_recent_proximity};
}

double Q_learner::q_value(const std::vector<double>& features) const {
    double sum = 0.0;
    const size_t n = std::min(weights_.size(), features.size());
    for (size_t i = 0; i < n; ++i) {
        sum += weights_[i] * features[i];
    }
    return sum;
}

std::string Q_learner::choose_action(
    Responder& responder,
    int current_time,
    const CityGraph& city,
    PendingTransition& pending,
    std::deque<std::string>& recent_incident_locations) {
    std::vector<std::string> valid_nodes;
    valid_nodes.reserve(candidate_nodes_.size());
    for (const auto& node_id : candidate_nodes_) {
        if (city.adj_list.find(node_id) != city.adj_list.end()) {
            valid_nodes.push_back(node_id);
        }
    }
    if (valid_nodes.empty()) {
        return responder.start_location;
    }

    const bool explore =
        (static_cast<double>(std::rand()) / static_cast<double>(RAND_MAX)) < epsilon_;

    std::string chosen_node = responder.start_location;
    std::vector<double> chosen_features;
    double best_q = -std::numeric_limits<double>::infinity();

    if (explore) {
        chosen_node = valid_nodes[std::rand() % valid_nodes.size()];
        chosen_features = features_for(responder, chosen_node, current_time, city, recent_incident_locations);
        best_q = q_value(chosen_features);
    } else {
        constexpr double kTieEps = 1e-9;
        bool has_best = false;

        // Evaluate current location first so ties default to staying put
        if (city.adj_list.find(responder.start_location) != city.adj_list.end()) {
            auto stay_feats = features_for(
                responder, responder.start_location, current_time, city, recent_incident_locations);
            best_q = q_value(stay_feats);
            chosen_node = responder.start_location;
            chosen_features = std::move(stay_feats);
            has_best = true;
        }

        for (const auto& cand : valid_nodes) {
            if (cand == responder.start_location) {
                continue;
            }
            auto feats = features_for(responder, cand, current_time, city, recent_incident_locations);
            double q_val = q_value(feats);

            if (!has_best || q_val > best_q + kTieEps) {
                best_q = q_val;
                chosen_node = cand;
                chosen_features = std::move(feats);
                has_best = true;
            }
        }
    }

    const double move_penalty = (chosen_node != responder.start_location) ? -1 : 0.0;

    pending.start_location = responder.start_location;
    pending.chosen_location = chosen_node;
    pending.active = true;
    pending.features = std::move(chosen_features);
    pending.q_value = best_q;
    pending.reward_acc = move_penalty;

    // std::cout << "Responder " << responder.responder_id << " chose action to move from "
    //           << responder.start_location << " to " << chosen_node
    //           << " with Q-value: " << best_q << " and reward: " << move_penalty << std::endl;

    return chosen_node;
}

void Q_learner::add_reward(PendingTransition& pending, double reward) {
    if (pending.active) {
        pending.reward_acc += reward;
    }
}

void Q_learner::update(
    const Responder& responder,
    PendingTransition& pending,
    double immediate_reward,
    const std::string& next_location,
    int next_time,
    const CityGraph& city,
    std::deque<std::string>& recent_incident_locations,
    bool terminal) {
    if (!pending.active) {
        return;
    }
    if (!learning_enabled_) {
        pending.active = false;
        pending.reward_acc = 0.0;
        return;
    }

    double max_next_q = 0.0;
    if (!terminal && !candidate_nodes_.empty()) {
        Responder probe = responder;
        probe.start_location = next_location;

        bool any_valid = false;
        max_next_q = -std::numeric_limits<double>::infinity();
        for (const auto& cand : candidate_nodes_) {
            if (city.adj_list.find(cand) == city.adj_list.end()) {
                continue;
            }
            auto next_feats = features_for(probe, cand, next_time, city, recent_incident_locations);
            double q_val = q_value(next_feats);
            if (!any_valid || q_val > max_next_q) {
                max_next_q = q_val;
                any_valid = true;
            }
        }
        if (!any_valid) {
            max_next_q = 0.0;
        }
    }

    const double total_r = pending.reward_acc + immediate_reward;
    const double target = terminal ? total_r : (total_r + gamma_ * max_next_q);
    const double diff = target - pending.q_value;

    const size_t n = std::min(weights_.size(), pending.features.size());
    for (size_t i = 0; i < n; ++i) {
        weights_[i] += alpha_ * diff * pending.features[i];
        // std::cout << "Updated weight[" << i << "] to " << weights_[i] << std::endl;
    }
    for (double& w : weights_) {
        w = std::max(0.0, w);
    }

    pending.active = false;
    pending.reward_acc = 0.0;
}

Q_learner::~Q_learner() {
    if (!save_weights("q_weights.txt")) {
        std::cerr << "Failed to save weights on destruction." << std::endl;
    }
    // std::cout << "Q_learner weights saved to q_weights.txt" << std::endl;
}