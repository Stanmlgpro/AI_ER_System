#pragma once

#include <string>
#include <vector>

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
    Q_learner(
        std::vector<std::string> candidate_nodes,
        double alpha = 0.05,
        double gamma = 0.9,
        double epsilon = 0.2);

    std::vector<double> features_for(
        const Responder& responder,
        const std::string& candidate_node,
        int current_time,
        const CityGraph& city) const;

    double q_value(const std::vector<double>& features) const;

    // Chooses a staging node via epsilon-greedy and records the pending (s, a)
    std::string choose_action(
        Responder& responder,
        int current_time,
        const CityGraph& city,
        PendingTransition& pending);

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
        bool terminal = false);

    const std::vector<double>& weights() const { return weights_; }
    const std::vector<std::string>& candidate_nodes() const { return candidate_nodes_; }

private:
    std::vector<std::string> candidate_nodes_;
    std::vector<double> weights_{0.0, 0.0, 0.0};
    double alpha_;
    double gamma_;
    double epsilon_;
};