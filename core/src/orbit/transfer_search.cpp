// See ksp/orbit/transfer_search.hpp. Every `co_await Spend(...)` is a place where KSP's worker thread simply keeps running.
#include "ksp/orbit/transfer_search.hpp"

#include <cmath>
#include <coroutine>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_util.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"

namespace ksp::transfer {
namespace {

constexpr double kPI = 3.141592653589793;
constexpr double kMax = std::numeric_limits<double>::max();

void Warn(const std::exception& e) { log::Warning(std::string("[TransferMath]: Exception: ") + e.what()); }

// The units left in this tick and where to go on.
struct Budget {
    std::int64_t left = 0;
    std::int64_t used = 0;
    std::coroutine_handle<> paused;

    struct Awaiter {
        Budget& budget;
        bool await_ready() const noexcept { return budget.left > 0; }
        void await_suspend(std::coroutine_handle<> h) const noexcept { budget.paused = h; }
        void await_resume() const noexcept {}
    };
    Awaiter Spend(int units) {
        left -= units;
        used += units;
        return Awaiter{*this};
    }
};

// A lazy coroutine that resumes its caller when it ends; destroying it destroys the callees it holds.
template <class T>
class Task {
public:
    struct promise_type {
        T value{};
        std::exception_ptr error;
        std::coroutine_handle<> caller = std::noop_coroutine();
        Task get_return_object() { return Task(std::coroutine_handle<promise_type>::from_promise(*this)); }
        std::suspend_always initial_suspend() noexcept { return {}; }
        struct Final {
            bool await_ready() const noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) const noexcept { return h.promise().caller; }
            void await_resume() const noexcept {}
        };
        Final final_suspend() noexcept { return {}; }
        void return_value(T v) { value = std::move(v); }
        void unhandled_exception() { error = std::current_exception(); }
    };

    Task() = default;
    explicit Task(std::coroutine_handle<promise_type> h) : handle_(h) {}
    Task(Task&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    Task& operator=(Task&& o) noexcept {
        if (this != &o) {
            if (handle_) handle_.destroy();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }
    ~Task() {
        if (handle_) handle_.destroy();
    }

    std::coroutine_handle<> handle() const { return handle_; }
    bool done() const { return handle_ && handle_.done(); }
    T result() {
        if (handle_.promise().error) std::rethrow_exception(handle_.promise().error);
        return std::move(handle_.promise().value);
    }

    bool await_ready() const noexcept { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> caller) noexcept {
        handle_.promise().caller = caller;
        return handle_;
    }
    T await_resume() { return result(); }

private:
    std::coroutine_handle<promise_type> handle_;
};

std::shared_ptr<Orbit> PatchAt(const Data& d, double UT) {
    std::shared_ptr<Orbit> orbit;
    if (d.currentPositionNode == nullptr) {
        if (d.solver != nullptr) orbit = d.solver->FindPatchContainingUT(UT);
    } else {
        orbit = d.currentPositionNode->nextPatch;
    }
    if (orbit == nullptr) throw std::runtime_error("NullReferenceException: no patch at the burn time");
    return orbit;
}

// InterceptBody plus the units it costs (spent by the caller's next co_await)
bool Intercept(const Orbit& startOrbit, CelestialBody& target, const Vector3d& dV, double UT, int maxIter,
               std::shared_ptr<Orbit>& intercept, double& closestApproach, int& cost) {
    int patches = 0;
    const bool r = InterceptBody(startOrbit, target, dV, UT, maxIter, intercept, closestApproach, &patches);
    cost = kCostPatch * (patches > 0 ? patches : 1);
    return r;
}

struct Found {
    bool found = false;
    Vector3d dV;
};

// TransferMath.cs:524
Task<Found> SearchDVRange(Budget& budget, double startDv, double endDv, double step, Vector3d dV, std::shared_ptr<Orbit> startOrbit,
                          CelestialBody& targetBody, double UT, double& closestApproach, Vector3d& newDV) {
    Found out{false, dV};
    newDV = dV;
    try {
        if (startDv > endDv) std::swap(startDv, endDv);
        const int num2 = static_cast<int>(std::fabs((std::fabs(endDv) - std::fabs(startDv)) / step)) - 1;
        int num3 = 0;
        for (double num4 = startDv; num4 < endDv; num4 += step) {
            if (num3 >= num2) break;
            const Vector3d vector3d(dV.x, dV.y, num4);
            std::shared_ptr<Orbit> intercept;
            double closestApproach2 = kMax;
            int cost = 0;
            const bool hit = Intercept(*startOrbit, targetBody, vector3d, UT, 3, intercept, closestApproach2, cost);
            co_await budget.Spend(cost);
            if (hit) {
                if (closestApproach2 > 0.0 && !(closestApproach2 >= targetBody.sphereOfInfluence)) {
                    out = {true, vector3d};
                    co_return out;
                }
            }
            if (closestApproach2 > 0.0 && closestApproach2 < kMax && closestApproach2 < closestApproach) {
                closestApproach = closestApproach2;
                newDV = vector3d;
            }
            num3++;
        }
    } catch (const std::exception& e) {
        Warn(e);
        newDV = dV;
        out = {false, dV};
    }
    co_return out;
}

// TransferMath.cs:485
Task<Found> FindIntercept(Budget& budget, std::shared_ptr<Orbit> startOrbit, CelestialBody& targetBody, Vector3d dV, double UT,
                          bool sameSOIXfer, double initialClosestApproach) {
    Found out{false, dV};
    try {
        double num = dV.z - static_cast<double>(sameSOIXfer ? 50 : 200);
        double num2 = dV.z + static_cast<double>(sameSOIXfer ? 50 : 200);
        double closestApproach = initialClosestApproach;
        Vector3d newDV;
        out = co_await SearchDVRange(budget, num, num2, 1.0, dV, startOrbit, targetBody, UT, closestApproach, newDV);
        if (out.found) co_return out;
        if (!(closestApproach == initialClosestApproach)) {
            num = newDV.z - 5.0;
            num2 = newDV.z + 5.0;
            Vector3d refined;
            out = co_await SearchDVRange(budget, num, num2, 0.1, newDV, startOrbit, targetBody, UT, closestApproach, refined);
        }
    } catch (const std::exception& e) {
        Warn(e);
        out = {false, dV};
    }
    co_return out;
}

// TransferMath.cs:214
Task<bool> CalculateCorrection(Budget& budget, Data& d, double startUT) {
    try {
        const Orbit* sourceOrbit = d.sourceBody != nullptr ? BodyOrbit(d.sourceBody) : nullptr;
        if (sourceOrbit != nullptr && !d.sourceBody->isStar) {
            NoBurnRequired(d);
            const Orbit* targetOrbit = BodyOrbit(d.targetBody);
            if (targetOrbit == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
            if (d.hasVessel && Orbit::RelativeInclination(*sourceOrbit, *targetOrbit) > 1.0) {
                double burnUT = 0.0, transferTime = 0.0;
                const std::shared_ptr<Orbit> starting = d.startingOrbit;
                if (starting == nullptr) throw std::runtime_error("NullReferenceException: startingOrbit");
                const Vector3d rhs = DVTimeInterCBXfer(*starting, startUT, *targetOrbit, true, burnUT, transferTime);
                const std::shared_ptr<Orbit> orbit = PatchAt(d, burnUT);
                d.transferdV = Vector3d(Vector3d::Dot(orbit->Radial(burnUT), rhs), Vector3d::Dot(-orbit->Normal(burnUT), rhs),
                                        Vector3d::Dot(orbit->Prograde(burnUT), rhs));
                d.startBurnTime = burnUT;
                double closestApproach = kMax;
                std::shared_ptr<Orbit> intercept;
                int cost = 0;
                bool flag = Intercept(*orbit, *d.targetBody, d.transferdV, burnUT, 10, intercept, closestApproach, cost);
                co_await budget.Spend(cost);
                if (intercept == nullptr) throw std::runtime_error("NullReferenceException: intercept");
                d.arrivalTime = Orbit::NextCloseApproachTime(*intercept, *targetOrbit, burnUT);
                d.transferTime = d.arrivalTime - burnUT;
                if (flag) co_return true;
                const bool sameSOIXfer = SameSOITransfer(d);
                const Found found = co_await FindIntercept(budget, orbit, *d.targetBody, d.transferdV, d.startBurnTime, sameSOIXfer,
                                                           closestApproach);
                flag = found.found;
                const Vector3d adjustedDV = found.dV;
                d.transferdV = adjustedDV;
                CelestialBody* parent = d.targetBody->referenceBody();
                Intercept(*orbit, *parent, adjustedDV, d.startBurnTime, 10, intercept, closestApproach, cost);
                co_await budget.Spend(cost);
                if (flag) co_return true;
                if (intercept != nullptr && intercept->referenceBody == parent) {
                    d.correctionBurnRequired = true;
                    double num = TimeToANDN(*intercept, *targetOrbit, d.startBurnTime, false, true, d.otherNodeTime);
                    if (std::isnan(num) || num < d.startBurnTime + d.transferTime * 30.0 / 100.0 ||
                        num > d.startBurnTime + d.transferTime * 80.0 / 100.0)
                        num = d.startBurnTime + d.transferTime / 2.0;
                    d.correctionBurnTime = num;
                    Vector3d secondDV;  // TransferMath.cs:309 CalculateCorrectionBurn
                    d.correctiondV = DeltaVToInterceptAtTime(*intercept, num, *targetOrbit, d.arrivalTime - num, secondDV);
                    if (std::isnan(d.correctiondV.x) || std::isnan(d.correctiondV.y) || std::isnan(d.correctiondV.z)) {
                        NoBurnRequired(d);
                        co_return false;
                    }
                    d.correctiondV = Vector3d(Vector3d::Dot(orbit->Radial(num), d.correctiondV),
                                              Vector3d::Dot(-orbit->Normal(num), d.correctiondV),
                                              Vector3d::Dot(orbit->Prograde(num), d.correctiondV));
                } else {
                    NoBurnRequired(d);
                }
            }
            co_return false;
        }
        co_return false;
    } catch (const std::exception& e) {
        Warn(e);
        co_return false;
    }
}

struct Worker {
    Budget budget;
    Data& d;
    double earliestStartUT;
    bool foundIntercept = false;

    // TransferTypeSimple.cs:540
    Task<bool> DidWeIntercept() {
        try {
            std::shared_ptr<Orbit> intercept;
            double closestApproach = kMax;
            Vector3d vector3d = d.transferdV;
            const std::shared_ptr<Orbit> orbit = PatchAt(d, d.startBurnTime);
            const bool flag = SameSOITransfer(d);
            if (flag) vector3d = Vector3d(0.0, 0.0, d.transferdV.magnitude());
            if (d.targetBody == nullptr) throw std::runtime_error("NullReferenceException: TargetBody");
            CelestialBody& target = *d.targetBody;
            int cost = 0;
            bool flag2 = Intercept(*orbit, target, vector3d, d.startBurnTime, 5, intercept, closestApproach, cost);
            co_await budget.Spend(cost);
            if (!flag2 && flag) {
                CalcSameSOITransferDV(d, *orbit, d.otherNodeTime);
                vector3d = Vector3d(0.0, 0.0, d.transferdV.magnitude());
                flag2 = Intercept(*orbit, target, vector3d, d.startBurnTime, 5, intercept, closestApproach, cost);
                co_await budget.Spend(cost);
            }
            const double num = SafeOrbitRadius(target);
            if (flag2 && closestApproach < num) {
                int num2 = 10;
                while (closestApproach < num && num2 > 0) {
                    vector3d = Vector3d(vector3d.x, vector3d.y,
                                        vector3d.z - static_cast<double>(GameSettings::MANEUVER_TOOL_CB_COLLISION_ADJUSTMENT));
                    flag2 = Intercept(*orbit, target, vector3d, d.startBurnTime, 5, intercept, closestApproach, cost);
                    num2--;
                    co_await budget.Spend(cost);
                }
                d.transferdV = vector3d;
            }
            if (!flag2 && !orbit->referenceBody->isStar) {
                const Found found = co_await FindIntercept(budget, orbit, target, vector3d, d.startBurnTime, flag, closestApproach);
                flag2 = found.found;
                if (flag2) d.transferdV = found.dV;
            }
            co_return flag2;
        } catch (const std::exception& e) {
            Warn(e);
            co_return false;
        }
    }

    // TransferTypeSimple.cs:456
    Task<double> FinalizeTransferDV(double startUT) {
        try {
            const std::shared_ptr<Orbit> startingOrbit = d.startingOrbit;
            const Orbit* orbit = BodyOrbit(d.targetBody);
            if (orbit == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
            if (FinalizeLambert(d, startUT, *startingOrbit, *orbit) == -1.0) co_return -1.0;
            if (d.ejectAngleRetrograde) d.ejectAngle = -kPI + d.ejectAngle;
            double num = kMax;
            double num2 = startUT;
            const double num3 = startUT;
            const Orbit* parentOrbit = BodyOrbit(startingOrbit->referenceBody);
            if (parentOrbit == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
            // (int)period of a period that is NaN or beyond int is int.MinValue on x64 Mono
            const double period = startingOrbit->period;
            const int end = (std::isnan(period) || std::fabs(period) >= 2147483648.0) ? std::numeric_limits<int>::min()
                                                                                        : static_cast<int>(period);
            const Vector3d prograde = parentOrbit->getOrbitalVelocityAtUT(num3);
            for (int num4 = 0; num4 < end; num4++) {
                const double num5 = num3 + static_cast<double>(num4);
                const double num6 = OrbitUtil::CurrentEjectionAngle(*startingOrbit, num5, prograde) * (kPI / 180.0);
                if (std::fabs(num6 - d.ejectAngle) < num) {
                    num = std::fabs(num6 - d.ejectAngle);
                    num2 = num5;
                }
                co_await budget.Spend(kCostEjection);
            }
            startUT = num2;
            if (FinalizeLambert(d, startUT, *startingOrbit, *orbit) == -1.0) co_return -1.0;
            if (!(co_await DidWeIntercept())) {
                if (!(co_await CalculateCorrection(budget, d, startUT))) {
                    foundIntercept = false;
                } else {
                    foundIntercept = true;
                    NoBurnRequired(d);
                }
            } else {
                foundIntercept = true;
                NoBurnRequired(d);
            }
            d.circularizedV = 0.0;
            co_return d.transferdV.magnitude() + d.circularizedV + d.correctiondV.magnitude();
        } catch (const std::exception& e) {
            Warn(e);
            co_return -1.0;
        }
    }

    // TransferTypeSimple.cs:362. The result is e.Cancel.
    Task<bool> Calculate() {
        try {
            if (d.hasVessel && d.startingOrbit != nullptr && d.targetBody != nullptr && d.sourceBody != nullptr) {
                d.calculationPercentage = 0;
                d.SetState(CalculationState::calculating);
                const std::shared_ptr<Orbit> startingOrbit = d.startingOrbit;
                const Orbit* orbit = BodyOrbit(d.targetBody);
                if (orbit == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
                const Orbit* parentOrbit = BodyOrbit(startingOrbit->referenceBody);
                const Orbit& sourceOrbit = parentOrbit != nullptr ? *parentOrbit : *startingOrbit;
                d.optimalPhaseAngleTime = AlignmentTime(d, &sourceOrbit, orbit, earliestStartUT);
                const double num = earliestStartUT;
                const double num2 = std::fabs(1.0 / (1.0 / orbit->period - 1.0 / sourceOrbit.period));
                const double a = 2.0 * num2;
                const double b = 2.0 * sourceOrbit.period;
                const double num3 = dotnet::Math::Min(a, b);
                if (SameSOITransfer(d)) {
                    d.startBurnTime = num + d.optimalPhaseAngleTime;
                    if (CalcSameSOITransferDV(d, *startingOrbit) == 0.0) {
                        foundIntercept = false;
                        co_return true;
                    }
                    if (!(co_await DidWeIntercept())) {
                        foundIntercept = false;
                    } else {
                        foundIntercept = true;
                        NoBurnRequired(d);
                    }
                    co_return false;
                }
                double num4 = num + d.optimalPhaseAngleTime;
                double num5 = kMax;
                double transferTime = kMax;
                const Orbit* hohmannFrom = startingOrbit->referenceBody->isStar ? startingOrbit.get() : parentOrbit;
                if (hohmannFrom == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
                const double num6 = HohmannTimeOfFlight(*hohmannFrom, *orbit);
                const double num7 = dotnet::Math::Max(num6 - orbit->period, num6 / 2.0);
                const double num8 = num7 + dotnet::Math::Min(2.0 * orbit->period, num6);
                const double num9 = num8 - num7;
                const double num10 = num3 / (static_cast<double>(kPorkChopWidth) - 1.0);
                const double num11 = num9 / (static_cast<double>(kPorkChopHeight) - 1.0);
                for (int i = 0; i < kPorkChopWidth; i++) {
                    for (double num12 = 0.0; num12 < static_cast<double>(kPorkChopHeight); num12 += 1.0) {
                        d.transferTime = num8 - num12 * num11;
                        const double num13 = num + static_cast<double>(i) * num10;
                        const double num14 = TransferDV(d, num13);
                        if (!(num14 == -1.0) && num14 < num5) {
                            num4 = num13;
                            num5 = num14;
                            transferTime = d.transferTime;
                        }
                        co_await budget.Spend(kCostLambert);
                    }
                    // bw_ProgressChanged (TransferTypeSimple.cs:343)
                    const int percentage = static_cast<int>(std::trunc(static_cast<double>(i) / kPorkChopWidth * 100.0));
                    if (percentage != d.calculationPercentage) {
                        d.calculationPercentage = percentage;
                        d.SetState(CalculationState::calculating);
                    }
                }
                if (num5 == kMax) num4 = num + d.optimalPhaseAngleTime;
                d.transferTime = transferTime;
                d.startBurnTime = num4;
                TransferDV(d, num4);
                if ((co_await FinalizeTransferDV(num4)) == -1.0) co_return true;
                co_return false;
            }
            co_return true;
        } catch (const std::exception& e) {
            Warn(e);
            co_return true;
        }
    }
};

}  // namespace

struct Search::State {
    Worker worker;
    Task<bool> root;
    bool started = false;
    bool done = false;
    bool cancelled = false;
    int steps = 0;
};

Search::Search(Data& data, double earliestStartUT) : state_(new State{Worker{Budget{}, data, earliestStartUT}, {}}) {
    state_->root = state_->worker.Calculate();
}

Search::~Search() = default;

bool Search::Step(int units) {
    State& s = *state_;
    if (s.done) return true;
    ++s.steps;
    s.worker.budget.left = units;
    std::coroutine_handle<> next = s.started ? std::exchange(s.worker.budget.paused, nullptr) : s.root.handle();
    s.started = true;
    if (next) next.resume();
    if (s.root.done()) {
        s.done = true;
        s.cancelled = s.root.result();
    }
    return s.done;
}

bool Search::Done() const { return state_->done; }
bool Search::Cancelled() const { return state_->cancelled; }
bool Search::FoundIntercept() const { return state_->worker.foundIntercept; }
std::int64_t Search::UnitsUsed() const { return state_->worker.budget.used; }
int Search::Steps() const { return state_->steps; }

}  // namespace ksp::transfer
