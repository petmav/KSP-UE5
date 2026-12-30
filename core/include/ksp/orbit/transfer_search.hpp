// The background worker of the maneuver tool: TransferTypeSimple.bw_CalculateTransfer / FinalizeTransferDV / DidWeIntercept
// (TransferTypeSimple.cs:362-599) with TransferMath.CalculateCorrection / FindIntercept / SearchDVRange (TransferMath.cs:214,
// :485, :524).
//
// KSP runs it on a System.ComponentModel.BackgroundWorker thread next to the game. kspcore has no second thread that could
// read the simulation safely, so the same code is a resumable task: Step(units) runs it until the units of one tick are used up.
// The order of every operation is the C#'s; only the places where it pauses are new. Destroying the Search is
// SafeAbortBackgroundWorker.Abort.
#pragma once

#include <cstdint>
#include <memory>

#include "ksp/orbit/transfer_math.hpp"

namespace ksp::transfer {

// Work units of one step of each loop (a unit is about a tenth of a microsecond of an optimised build on the development PC).
inline constexpr int kCostLambert = 25;    // one cell of the porkchop grid: TransferMath.TransferDV
inline constexpr int kCostEjection = 3;    // one second of the ejection-angle scan in FinalizeTransferDV
inline constexpr int kCostPatch = 200;     // one PatchedConics.CalculatePatch inside InterceptBody
// Default units per tick (about 3 ms on the development PC).
inline constexpr int kUnitsPerTick = 10000;
// Units of one second of KSP's worker thread, for MANEUVER_TOOL_CALC_TIMEOUT (measured: Kerbin to Duna is 2.1 million units, 0.6 s).
inline constexpr std::int64_t kUnitsPerSecond = 4000000;

inline constexpr int kPorkChopWidth = 292;   // TransferTypeSimple.cs:31
inline constexpr int kPorkChopHeight = 292;  // TransferTypeSimple.cs:33

class Search {
public:
    // bw_CalculateTransfer (TransferTypeSimple.cs:362). `data` must outlive the search.
    Search(Data& data, double earliestStartUT);
    Search(const Search&) = delete;
    Search& operator=(const Search&) = delete;
    ~Search();

    // Runs until about `units` are used or the work ends. True when it has ended.
    bool Step(int units);
    bool Done() const;
    // e.Cancel of RunWorkerCompletedEventArgs (only meaningful when Done)
    bool Cancelled() const;
    // TransferTypeSimple.foundIntercept (only meaningful when Done and not Cancelled; the SameSOI case that cancels leaves false)
    bool FoundIntercept() const;
    // units used so far, and the number of Step calls
    std::int64_t UnitsUsed() const;
    int Steps() const;

    struct State;

private:
    std::unique_ptr<State> state_;
};

}  // namespace ksp::transfer
