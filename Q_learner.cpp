#include "Q_learner.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

// Adjust these two includes to match your project's exact header names
#include "city_graph.h"
#include "responders.h"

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
    double alpha,
    double gamma,
    double epsilon)
    : candidate_nodes_(std::move(candidate_nodes)),
      alpha_(alpha),
      gamma_(gamma),
      epsilon_(epsilon) {}

std::vector<double> Q_learner::features_for(
    const Responder& responder,
    const std::string& candidate_node,
    int current_time,
    const CityGraph& city) const {
    double f_stay = (candidate_node == responder.start_location) ? 1.0 : 0.0;

    double travel = shortest_travel_time(city, responder.start_location, candidate_node);
    double f_inv_travel = std::isfinite(travel) ? (1.0 / (1.0 + travel)) : 0.0;

    double f_degree = 0.0;
    const auto adj_it = city.adj_list.find(candidate_node);
    if (adj_it != city.adj_list.end()) {
        f_degree = static_cast<double>(adj_it->second.size()) / 10.0;
    }

    return {f_stay, f_inv_travel, f_degree};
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
    PendingTransition& pending) {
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

    std::string chosen_node = valid_nodes.front();
    std::vector<double> chosen_features;
    double best_q = -std::numeric_limits<double>::infinity();

    if (explore) {
        chosen_node = valid_nodes[std::rand() % valid_nodes.size()];
        chosen_features = features_for(responder, chosen_node, current_time, city);
        best_q = q_value(chosen_features);
    } else {
        for (const auto& cand : valid_nodes) {
            auto feats = features_for(responder, cand, current_time, city);
            double q_val = q_value(feats);
            if (q_val > best_q) {
                best_q = q_val;
                chosen_node = cand;
                chosen_features = std::move(feats);
            }
        }
    }

    const double move_penalty = (chosen_node != responder.start_location) ? -0.1 : 0.0;

    pending.active = true;
    pending.start_location = responder.start_location;
    pending.chosen_location = chosen_node;
    pending.features = std::move(chosen_features);
    pending.q_value = best_q;
    pending.reward_acc = move_penalty;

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
    bool terminal) {
    if (!pending.active) {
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
            auto next_feats = features_for(probe, cand, next_time, city);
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
    }

    pending.active = false;
    pending.reward_acc = 0.0;
}