//
// Created by david on 12/20/26.
//

#ifndef REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
#define REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
#include <ranges>
#include <unordered_map>
#include <vector>

struct ReplicaEntry {
    size_t repl_offset;
};

class ReplicaRegistry {
public:
    void register_replica(int fd, ReplicaEntry entry = {.repl_offset = 0}) {
        replicas_.insert({fd, entry});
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

    void update_replica_offset(int fd, size_t new_offset) {
        replicas_[fd].repl_offset = new_offset;
    }

    size_t replicas_with_offset(size_t target_offset) {
        size_t counter{0};

        for (auto &[repl_offset]: replicas_ | std::views::values) {
            if (repl_offset >= target_offset) {
                counter++;
            }
        }

        return counter;
    }
private:
    std::unordered_map<int, ReplicaEntry> replicas_;
};


#endif //REDIS_CORE_STARTER_CPP_REPLICAREGISTRY_H
