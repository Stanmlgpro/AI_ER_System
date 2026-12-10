#ifndef EMULATOR_H
#define EMULATOR_H

#include "city_graph.h"
#include "incidents.h"
#include "responders.h"
#include "documentor.h"
#include "Q_learner.h"
#include <deque>

class Emulator {
    public:
        Emulator(Documentor& documentor, CityGraph* city_, const std::vector<Incident>& incidents_, const std::vector<Responder>& responders_);

        void handle_new_incidents(int current_time);
        void sort_incidents();
        void handle_unresolved_incidents(int current_time);
        void handle_prepositioning(int current_time);
        double calculate_end_reward(const Responder& responder, const PendingTransition& pending, int current_time) const;

        void run_tick(int current_time);
        bool check_end_conditions() const;
        void set_use_dl(bool use_dl_);

        ~Emulator();

    private:
        Documentor& documentor;
        CityGraph* city;
        std::vector<Incident> incidents;
        std::vector<Incident> unresolved_incidents;
        std::vector<Responder> responders;
        std::unordered_map<std::string, PendingTransition> pending_transitions;
        std::deque<std::string> recent_incident_locations;
        static constexpr size_t kMaxRecentIncidents = 10;
        Q_learner q_learner;
        bool use_dl = false;

        bool find_responder_for_incident(Incident& incident, std::vector<Responder>& available_responders, int current_time);
};

#endif // EMULATOR_H