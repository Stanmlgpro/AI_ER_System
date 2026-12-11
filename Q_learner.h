#pragma once

#include <string>
#include <vector>
#include <deque>

struct CityGraph;
struct Responder;

struct PendingTransition {
    bool active = false;
    std::string start_location;
    std::string chosen_location;
    std::vector<double> features;
    double q_value = 0.0;
    double reward_acc = 0.0;
};

class Q_learner {
public:
    Q_learner() = default;
    Q_learner(
        std::vector<std::string> candidate_nodes,
        bool learning_enabled = true,
        double alpha = 0.005,
        double gamma = 0.9,
        double epsilon = 0.15);

    std::vector<double> features_for(
    const Responder& responder,
    const std::string& candidate_node,
    int current_time,
    const CityGraph& city,
    std::deque<std::string>& recent_incident_locations) const;

    double q_value(const std::vector<double>& features) const;

    bool load_weights(const std::string& path);
    bool save_weights(const std::string& path) const;

    // Chooses a staging node via epsilon-greedy and records the pending (s, a)
    std::string choose_action(
        Responder& responder,
        int current_time,
        const CityGraph& city,
        PendingTransition& pending,
        std::deque<std::string>& recent_incident_locations);

    // Accumulates shaping/outcome reward onto a pending transition
    void add_reward(PendingTransition& pending, double reward);

    // Applies Approximate Q-learning weight update:
    // diff = (r + gamma * max_a' Q(s', a')) - Q(s, a)
    // w_i  <- w_i + alpha * diff * f_i(s, a)
    void update(
        const Responder& responder,
        PendingTransition& pending,
        double immediate_reward,
        const std::string& next_location,
        int next_time,
        const CityGraph& city,
        std::deque<std::string>& recent_incident_locations,
        bool terminal = false);

    const std::vector<double>& weights() const { return weights_; }
    const std::vector<std::string>& candidate_nodes() const { return candidate_nodes_; }

    ~Q_learner();

private:
    std::vector<std::string> candidate_nodes_;
    std::vector<double> weights_{0.0, 0.0, 0.0, 0.0};
    double alpha_;
    double gamma_;
    double epsilon_;
    bool learning_enabled_ = true;
};