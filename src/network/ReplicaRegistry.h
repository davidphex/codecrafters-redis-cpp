//
// Created by david on 12/20/26.
//

#ifndef REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
#define REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
#include <ranges>
#include <unordered_map>
#include <vector>

struct ReplicaEntry {

};

class ReplicaRegistry {
public:
    void register_replica(int fd, ReplicaEntry entry) {
        replicas_.insert({fd, {}});
    }
    std::vector<int> get_replicas_fd() {
        return replicas_ | std::views::keys | std::ranges::to<std::vector>();
    }
    void remove_replica(const int fd) {
        replicas_.erase(fd);
    }
    size_t num_of_replicas() const {
        return replicas_.size();
    }
private:
    std::unordered_map<int, ReplicaEntry> replicas_;
};


#endif //REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
