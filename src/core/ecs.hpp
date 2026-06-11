#pragma once

#include "core/assert.hpp"
#include "core/types.hpp"

#include <memory>
#include <tuple>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// Minimal sparse-set ECS
// ---------------------------------------------------------------------------
//
// An entity is a 32-bit handle: 24 bits of index + 8 bits of generation. The
// generation lets a recycled index reject stale handles — destroy an entity,
// create a new one in the same slot, and the old handle compares as dead.
//
// Each component type gets a Pool: a sparse array (entity index -> dense slot)
// over a packed dense array (cache-friendly iteration). add/get/remove are
// O(1); remove is swap-and-pop.
//
// This is deliberately small and dependency-free — it's a learning codebase
// and one player entity today. If component counts or perf ever demand it,
// EnTT is a drop-in replacement with the same mental model.
// LEWS_TODO(ecs): revisit (groups, signals, multi-archetype views) only if
// profiling shows this is a bottleneck.

namespace lews {

struct Entity {
    static constexpr u32 kIndexBits = 24;
    static constexpr u32 kGenBits   = 32 - kIndexBits;  // 8
    static constexpr u32 kIndexMask = (1u << kIndexBits) - 1;
    static constexpr u32 kGenMask   = (1u << kGenBits) - 1;
    static constexpr u32 kInvalid   = 0xFFFFFFFFu;

    u32 value = kInvalid;

    u32 index() const { return value & kIndexMask; }
    u32 generation() const { return (value >> kIndexBits) & kGenMask; }
    bool valid() const { return value != kInvalid; }

    bool operator==(const Entity& o) const { return value == o.value; }
    bool operator!=(const Entity& o) const { return value != o.value; }
};

inline constexpr Entity kNullEntity{Entity::kInvalid};

namespace detail {

class IPool {
public:
    virtual ~IPool() = default;
    virtual void remove(u32 entity_index) = 0;
    virtual bool contains(u32 entity_index) const = 0;
};

template <class T>
class Pool : public IPool {
public:
    static constexpr u32 kNpos = 0xFFFFFFFFu;

    bool contains(u32 ei) const override {
        return ei < sparse_.size() && sparse_[ei] != kNpos;
    }

    template <class... Args>
    T& emplace(u32 ei, Args&&... args) {
        if (ei >= sparse_.size()) sparse_.resize(ei + 1, kNpos);
        if (sparse_[ei] != kNpos) {  // already present: overwrite in place
            dense_[sparse_[ei]] = T{std::forward<Args>(args)...};
            return dense_[sparse_[ei]];
        }
        sparse_[ei] = static_cast<u32>(dense_.size());
        dense_entity_.push_back(ei);
        dense_.emplace_back(std::forward<Args>(args)...);
        return dense_.back();
    }

    void remove(u32 ei) override {
        if (!contains(ei)) return;
        const u32 di = sparse_[ei];
        const u32 last = static_cast<u32>(dense_.size() - 1);
        // Swap the removed slot with the last, then pop — keeps dense packed.
        dense_[di] = std::move(dense_[last]);
        dense_entity_[di] = dense_entity_[last];
        sparse_[dense_entity_[di]] = di;
        dense_.pop_back();
        dense_entity_.pop_back();
        sparse_[ei] = kNpos;
    }

    T& get(u32 ei) { return dense_[sparse_[ei]]; }
    const T& get(u32 ei) const { return dense_[sparse_[ei]]; }

    const std::vector<u32>& entities() const { return dense_entity_; }

private:
    std::vector<u32> sparse_;        // entity index -> dense index (or kNpos)
    std::vector<u32> dense_entity_;  // dense index -> entity index
    std::vector<T>   dense_;         // dense index -> component value
};

}  // namespace detail

class Registry {
public:
    Entity create() {
        u32 idx;
        if (!free_.empty()) {
            idx = free_.back();
            free_.pop_back();
        } else {
            idx = static_cast<u32>(generations_.size());
            generations_.push_back(0);
        }
        ++alive_;
        return compose(idx);
    }

    bool alive(Entity e) const {
        const u32 idx = e.index();
        return e.valid() && idx < generations_.size() &&
               generations_[idx] == e.generation();
    }

    void destroy(Entity e) {
        if (!alive(e)) return;
        const u32 idx = e.index();
        for (auto& [ti, p] : pools_) p->remove(idx);
        generations_[idx] = (generations_[idx] + 1) & Entity::kGenMask;
        free_.push_back(idx);
        --alive_;
    }

    usize size() const { return alive_; }

    template <class T, class... Args>
    T& add(Entity e, Args&&... args) {
        LEWS_ASSERT(alive(e), "Registry::add on a dead entity");
        return pool<T>().emplace(e.index(), std::forward<Args>(args)...);
    }

    template <class T>
    bool has(Entity e) const {
        if (!alive(e)) return false;
        const detail::Pool<T>* p = find_pool<T>();
        return p && p->contains(e.index());
    }

    template <class T>
    T& get(Entity e) {
        LEWS_ASSERT(has<T>(e), "Registry::get: entity lacks component");
        return pool<T>().get(e.index());
    }

    template <class T>
    T* try_get(Entity e) {
        if (!alive(e)) return nullptr;
        detail::Pool<T>* p = find_pool<T>();
        return (p && p->contains(e.index())) ? &p->get(e.index()) : nullptr;
    }

    template <class T>
    void remove(Entity e) {
        if (detail::Pool<T>* p = find_pool<T>()) p->remove(e.index());
    }

    // Invoke fn(Entity, Ts&...) for every alive entity that has all of Ts.
    // Iterates a snapshot of the first component's pool, so fn may add/remove
    // components without invalidating the loop.
    template <class... Ts, class Fn>
    void view(Fn&& fn) {
        static_assert(sizeof...(Ts) >= 1, "view needs at least one component");
        using First = std::tuple_element_t<0, std::tuple<Ts...>>;
        const std::vector<u32> indices = pool<First>().entities();  // snapshot
        for (u32 ei : indices) {
            if ((has_in_pool<Ts>(ei) && ...)) {
                Entity e = compose(ei);
                fn(e, pool<Ts>().get(ei)...);
            }
        }
    }

private:
    Entity compose(u32 idx) const {
        return Entity{((generations_[idx] & Entity::kGenMask) << Entity::kIndexBits) |
                      (idx & Entity::kIndexMask)};
    }

    template <class T>
    detail::Pool<T>& pool() {
        std::unique_ptr<detail::IPool>& slot = pools_[std::type_index(typeid(T))];
        if (!slot) slot = std::make_unique<detail::Pool<T>>();
        return *static_cast<detail::Pool<T>*>(slot.get());
    }

    template <class T>
    detail::Pool<T>* find_pool() {
        auto it = pools_.find(std::type_index(typeid(T)));
        return it == pools_.end() ? nullptr
                                  : static_cast<detail::Pool<T>*>(it->second.get());
    }

    template <class T>
    const detail::Pool<T>* find_pool() const {
        auto it = pools_.find(std::type_index(typeid(T)));
        return it == pools_.end()
                   ? nullptr
                   : static_cast<const detail::Pool<T>*>(it->second.get());
    }

    template <class T>
    bool has_in_pool(u32 ei) {
        detail::Pool<T>* p = find_pool<T>();
        return p && p->contains(ei);
    }

    std::vector<u32> generations_;  // per entity index, bumped on destroy
    std::vector<u32> free_;         // recycled indices
    usize alive_ = 0;
    std::unordered_map<std::type_index, std::unique_ptr<detail::IPool>> pools_;
};

}  // namespace lews
