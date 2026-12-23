// WP-FIX-16: a field that refers to an object Unity may destroy. In C# such a reference compares equal to null afterwards (UnityEngine.Object's
// operator ==) and its managed memory stays readable; a plain pointer would read freed memory. The class has a public member
// `LifeToken lifeToken;` and UnityLink<T> becomes null when the object is freed. (For vessels: ksp/vessel/vessel_link.hpp.)
#pragma once

#include <cstddef>
#include <memory>

namespace ksp {

class LifeToken {
public:
    LifeToken() : alive_(std::make_shared<const bool>(true)) {}
    LifeToken(const LifeToken&) : LifeToken() {}  // a copy is an object of its own
    LifeToken& operator=(const LifeToken&) { return *this; }
    std::weak_ptr<const bool> Watch() const { return alive_; }

private:
    std::shared_ptr<const bool> alive_;
};

template <class T>
class UnityLink {
public:
    UnityLink() = default;
    UnityLink(std::nullptr_t) {}
    UnityLink(T* object) : object_(object) {
        if (object != nullptr) alive_ = object->lifeToken.Watch();
    }
    operator T*() const { return alive_.expired() ? nullptr : object_; }
    T* operator->() const { return *this; }

private:
    T* object_ = nullptr;
    std::weak_ptr<const bool> alive_;
};

}  // namespace ksp
