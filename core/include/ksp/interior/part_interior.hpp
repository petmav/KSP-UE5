// WP-34a: what Part.cs asks of its InternalModel when the crew changes (Part.cs:2260 RemoveCrewmember, :2279 AddCrewmember, :2310
// AddCrewmemberAt). Kept apart from internal_model.hpp so that part.hpp does not depend on the interior domain.
#pragma once

#include <memory>

namespace ksp {

class ProtoCrewMember;

namespace interior {

class IPartInterior {
public:
    virtual ~IPartInterior() = default;
    // internalModel.SitKerbalAt(crew, internalModel.GetNextAvailableSeat()); false when there is no free seat
    virtual bool SitKerbalAtNextSeat(ProtoCrewMember& crew) = 0;
    // internalModel.SitKerbalAt(crew, internalModel.seats[seatIndex]) if seatIndex is in range (false otherwise)
    virtual bool SitKerbalAtIndex(ProtoCrewMember& crew, int seatIndex) = 0;
    virtual int SeatCount() const = 0;
    // internalModel.UnseatKerbal(crew)
    virtual void UnseatKerbal(ProtoCrewMember& crew) = 0;
};

}  // namespace interior
}  // namespace ksp
