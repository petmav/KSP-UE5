// WP-58a: CheatOptions.cs (the switches of KSP's Alt+F12 screen), process-wide as the C# statics are. All off by default. The modules that
// keep a seam of their own (ResourceFlowEnvironment, PartContactEnvironment, ...) get these values from host/debug_host.cpp; code without a
// seam (Part's temperature / pressure / g limits, the joint breaking) reads them here.
#pragma once

#include <cstdint>

namespace ksp {

// CheatOptions.cs:1
struct CheatOptions {
    static inline bool PauseOnVesselUnpack = false;             // :3 (Vessel.cs:2474 Debug.Break: the Unity editor only, nothing here)
    static inline bool UnbreakableJoints = false;               // :5
    static inline bool NoCrashDamage = false;                   // :7
    static inline bool IgnoreMaxTemperature = false;            // :9
    static inline bool InfinitePropellant = false;              // :11
    static inline bool InfiniteElectricity = false;             // :13
    static inline bool BiomesVisible = false;                   // :15 (the map view's overlay: the shell's)
    static inline bool AllowPartClipping = false;               // :17
    static inline bool NonStrictAttachmentOrientation = false;  // :19
    static inline bool IgnoreAgencyMindsetOnContracts = false;  // :21
    static inline bool IgnoreEVAConstructionMassLimit = false;  // :23
    static inline bool IgnoreKerbalInventoryLimits = false;     // :25
    static inline bool MiddleMouseClickSetPosition = false;     // :27 (the click is the shell's: it sends setposition)

    static void Reset() {
        PauseOnVesselUnpack = UnbreakableJoints = NoCrashDamage = IgnoreMaxTemperature = InfinitePropellant = InfiniteElectricity = false;
        BiomesVisible = AllowPartClipping = NonStrictAttachmentOrientation = IgnoreAgencyMindsetOnContracts = false;
        IgnoreEVAConstructionMassLimit = IgnoreKerbalInventoryLimits = MiddleMouseClickSetPosition = false;
    }
};

}  // namespace ksp
