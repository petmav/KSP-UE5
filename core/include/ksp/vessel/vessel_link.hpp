// WP-FIX-12: a field of type Vessel that outlives the vessel. In C# a reference to a destroyed Unity object compares equal to null
// (UnityEngine.Object's operator ==); a plain Vessel* would point at freed memory. Contracts and deployed science keep such references over
// many frames, while the vessel may be recovered, docked, cleaned up or destroyed.
#pragma once

#include <cstddef>
#include <memory>

namespace ksp {

class Vessel;

class VesselLink {
public:
    VesselLink() = default;
    VesselLink(std::nullptr_t) {}
    VesselLink(Vessel* vessel);  // src/vessel/vessel.cpp

    operator Vessel*() const { return alive_.expired() ? nullptr : vessel_; }
    Vessel* operator->() const { return *this; }

private:
    Vessel* vessel_ = nullptr;
    std::weak_ptr<const bool> alive_;
};

}  // namespace ksp
