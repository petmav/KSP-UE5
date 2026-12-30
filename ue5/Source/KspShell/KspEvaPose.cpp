#include "KspEvaPose.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace KspEva
{
FRot Mul(const FRot& A, const FRot& B)
{
	return { A.W * B.X + A.X * B.W + A.Y * B.Z - A.Z * B.Y, A.W * B.Y + A.Y * B.W + A.Z * B.X - A.X * B.Z,
		A.W * B.Z + A.Z * B.W + A.X * B.Y - A.Y * B.X, A.W * B.W - A.X * B.X - A.Y * B.Y - A.Z * B.Z };
}

FRot Inverse(const FRot& Q)
{
	return { -Q.X, -Q.Y, -Q.Z, Q.W };
}

FRot Normalized(const FRot& Q)
{
	const float Length = std::sqrt(Q.X * Q.X + Q.Y * Q.Y + Q.Z * Q.Z + Q.W * Q.W);
	return Length > 1e-12f ? FRot{ Q.X / Length, Q.Y / Length, Q.Z / Length, Q.W / Length } : FRot{};
}

FVec Rotate(const FRot& Q, const FVec& V)
{
	const FVec T{ 2.0f * (Q.Y * V.Z - Q.Z * V.Y), 2.0f * (Q.Z * V.X - Q.X * V.Z), 2.0f * (Q.X * V.Y - Q.Y * V.X) };
	return { V.X + Q.W * T.X + (Q.Y * T.Z - Q.Z * T.Y), V.Y + Q.W * T.Y + (Q.Z * T.X - Q.X * T.Z), V.Z + Q.W * T.Z + (Q.X * T.Y - Q.Y * T.X) };
}

FAffine Mul(const FAffine& A, const FAffine& B)
{
	FAffine Out;
	for (int R = 0; R < 3; ++R)
	{
		for (int C = 0; C < 4; ++C)
		{
			Out.M[R][C] = A.M[R][0] * B.M[0][C] + A.M[R][1] * B.M[1][C] + A.M[R][2] * B.M[2][C] + (C == 3 ? A.M[R][3] : 0.0f);
		}
	}
	return Out;
}

FVec Mul(const FAffine& A, const FVec& P)
{
	return { A.M[0][0] * P.X + A.M[0][1] * P.Y + A.M[0][2] * P.Z + A.M[0][3], A.M[1][0] * P.X + A.M[1][1] * P.Y + A.M[1][2] * P.Z + A.M[1][3],
		A.M[2][0] * P.X + A.M[2][1] * P.Y + A.M[2][2] * P.Z + A.M[2][3] };
}

FAffine Inverse(const FAffine& A)
{
	const float(&M)[3][4] = A.M;
	const float Det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
		M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
	const float D = Det != 0.0f ? 1.0f / Det : 0.0f;
	FAffine Out;
	for (int R = 0; R < 3; ++R)
	{
		for (int C = 0; C < 3; ++C)
		{
			const int R1 = (C + 1) % 3, R2 = (C + 2) % 3, C1 = (R + 1) % 3, C2 = (R + 2) % 3;
			Out.M[R][C] = (M[R1][C1] * M[R2][C2] - M[R1][C2] * M[R2][C1]) * D;
		}
	}
	for (int R = 0; R < 3; ++R)
	{
		Out.M[R][3] = -(Out.M[R][0] * M[0][3] + Out.M[R][1] * M[1][3] + Out.M[R][2] * M[2][3]);
	}
	return Out;
}

FAffine ToAffine(const FTrs& T)
{
	const FRot& Q = T.Rotation;
	const float S[3] = { T.Scale.X, T.Scale.Y, T.Scale.Z };
	const float R[3][3] = {
		{ 1.0f - 2.0f * (Q.Y * Q.Y + Q.Z * Q.Z), 2.0f * (Q.X * Q.Y - Q.W * Q.Z), 2.0f * (Q.X * Q.Z + Q.W * Q.Y) },
		{ 2.0f * (Q.X * Q.Y + Q.W * Q.Z), 1.0f - 2.0f * (Q.X * Q.X + Q.Z * Q.Z), 2.0f * (Q.Y * Q.Z - Q.W * Q.X) },
		{ 2.0f * (Q.X * Q.Z - Q.W * Q.Y), 2.0f * (Q.Y * Q.Z + Q.W * Q.X), 1.0f - 2.0f * (Q.X * Q.X + Q.Y * Q.Y) } };
	FAffine Out;
	for (int Row = 0; Row < 3; ++Row)
	{
		for (int C = 0; C < 3; ++C)
		{
			Out.M[Row][C] = R[Row][C] * S[C];
		}
	}
	Out.M[0][3] = T.Position.X;
	Out.M[1][3] = T.Position.Y;
	Out.M[2][3] = T.Position.Z;
	return Out;
}

FAffine ToUnreal(const FAffine& A)
{
	// Unreal's axis i is Unity's axis From[i]
	constexpr int From[3] = { 2, 0, 1 };
	FAffine Out;
	for (int R = 0; R < 3; ++R)
	{
		for (int C = 0; C < 3; ++C)
		{
			Out.M[R][C] = A.M[From[R]][From[C]];
		}
		Out.M[R][3] = A.M[From[R]][3] * 100.0f;
	}
	return Out;
}

// ---- clips

float WrapTime(double Time, float Length, int WrapMode)
{
	if (!(Length > 0.0f))
	{
		return 0.0f;
	}
	const double L = Length;
	if (WrapMode == WrapLoop || WrapMode == WrapPingPong)
	{
		const double Rounds = std::floor(Time / L);
		const double In = std::min(std::max(Time - Rounds * L, 0.0), L);
		return static_cast<float>(WrapMode == WrapPingPong && std::fmod(std::fabs(Rounds), 2.0) == 1.0 ? L - In : In);
	}
	return static_cast<float>(std::min(std::max(Time, 0.0), L));
}

namespace
{
void Unit(double* Q)
{
	const double Length = std::sqrt(Q[0] * Q[0] + Q[1] * Q[1] + Q[2] * Q[2] + Q[3] * Q[3]);
	for (int I = 0; I < 4; ++I)
	{
		Q[I] = Length > 1e-12 ? Q[I] / Length : I == 3 ? 1.0 : 0.0;
	}
}
}

void Sample(const FClips& Clips, const FCurve& Curve, float Time, double* Out)
{
	const int N = Curve.Kind == 0 ? 4 : 3;
	const int Stride = 1 + 3 * N;
	const float* Keys = Clips.Keys.data() + Curve.First;
	// the last key that is not after Time
	int Low = 0, High = Curve.NumKeys;
	while (High - Low > 1)
	{
		const int Mid = (Low + High) / 2;
		(Keys[Mid * Stride] <= Time ? Low : High) = Mid;
	}
	const float* A = Keys + Low * Stride;
	if (Time <= A[0] || Low + 1 >= Curve.NumKeys)
	{
		std::copy(A + 1, A + 1 + N, Out);
	}
	else
	{
		const float* B = A + Stride;
		const double Step = static_cast<double>(B[0]) - A[0];
		const double T = (static_cast<double>(Time) - A[0]) / Step;
		const double T2 = T * T, T3 = T2 * T;
		const double H00 = 2.0 * T3 - 3.0 * T2 + 1.0, H10 = (T3 - 2.0 * T2 + T) * Step, H01 = 3.0 * T2 - 2.0 * T3, H11 = (T3 - T2) * Step;
		for (int I = 0; I < N; ++I)
		{
			const float OutSlope = A[1 + 2 * N + I], InSlope = B[1 + N + I];
			// an infinite slope: the value stays until the next key
			Out[I] = std::isfinite(OutSlope) && std::isfinite(InSlope) ? H00 * A[1 + I] + H10 * OutSlope + H01 * B[1 + I] + H11 * InSlope : A[1 + I];
		}
	}
	if (N == 4)
	{
		Unit(Out);
	}
}

// ---- the rig

void FState::AddMixing(const std::vector<FNode>& Nodes, int Node, bool bRecursive)
{
	Mask.resize(Nodes.size(), 0);
	if (Node < 0)
	{
		return;
	}
	Mask[Node] = 1;
	for (std::size_t I = Node + 1; bRecursive && I < Nodes.size(); ++I)
	{
		for (int Up = Nodes[I].Parent; Up >= Node; Up = Nodes[Up].Parent)
		{
			if (Up == Node)
			{
				Mask[I] = 1;
				break;
			}
		}
	}
}

int FRig::FindPath(int Root, const std::string& Path) const
{
	if (Path.empty())
	{
		return Root;
	}
	const std::size_t Slash = Path.find('/');
	const std::string Name = Path.substr(0, Slash);
	for (int I = Root + 1; I < static_cast<int>(Nodes.size()); ++I)
	{
		if (Nodes[I].Parent == Root && Nodes[I].Name == Name)
		{
			return Slash == std::string::npos ? I : FindPath(I, Path.substr(Slash + 1));
		}
	}
	return -1;
}

int FRig::Bind(FState& State, const FClips& Clips) const
{
	int Lost = 0;
	State.Targets.clear();
	for (const FCurve& Curve : Clips.Clips[State.Clip].Curves)
	{
		const int Node = FindPath(State.Root, Clips.Paths[Curve.Path]);
		State.Targets.push_back(Node);
		Lost += Node < 0;
	}
	return Lost;
}

const FState* FRig::Find(const std::string& Name) const
{
	for (const FState& State : States)
	{
		if (State.Name == Name)
		{
			return &State;
		}
	}
	return nullptr;
}

void FRig::Build()
{
	const int N = static_cast<int>(Nodes.size());
	End.assign(N, 0);
	for (int I = N - 1; I >= 0; --I)
	{
		End[I] = std::max(End[I], I + 1);
		if (Nodes[I].Parent >= 0)
		{
			End[Nodes[I].Parent] = std::max(End[Nodes[I].Parent], End[I]);
		}
	}
	RestPose.Local.resize(N);
	RestPose.Rotation.resize(N);
	RestPose.World.resize(N);
	for (int I = 0; I < N; ++I)
	{
		RestPose.Local[I] = Nodes[I].Rest;
	}
	Place(RestPose, 0, N);
	// TrackRigObject.Initialize (TrackRigObject.cs:34), when the new kerbal wakes: FlightEVA.cs:206 and ProtoPartSnapshot.cs:812 switch it on
	// before they turn it, so the difference of the places is one of the prefab's own axes
	for (FTrack& Track : Tracks)
	{
		const FVec A = RestPose.Position(Track.Node), B = RestPose.Position(Track.Target);
		Track.Offset = { A.X - B.X, A.Y - B.Y, A.Z - B.Z };
		Track.OffsetRotation = Mul(Inverse(RestPose.Rotation[Track.Target]), RestPose.Rotation[Track.Node]);
	}
}

void FRig::Place(FPose& Pose, int First, int Last) const
{
	for (int I = First; I < Last; ++I)
	{
		const int Up = Nodes[I].Parent;
		const FTrs& Local = Pose.Local[I];
		Pose.World[I] = Up < 0 ? ToAffine(Local) : Mul(Pose.World[Up], ToAffine(Local));
		Pose.Rotation[I] = Up < 0 ? Local.Rotation : Normalized(Mul(Pose.Rotation[Up], Local.Rotation));
	}
}

void FRig::SetPlace(FPose& Pose, int Node, const FVec& Position, const FRot& Rotation) const
{
	const int Up = Nodes[Node].Parent;
	FTrs& Local = Pose.Local[Node];
	Local.Rotation = Up < 0 ? Rotation : Mul(Inverse(Pose.Rotation[Up]), Rotation);
	Local.Position = Up < 0 ? Position : Mul(Inverse(Pose.World[Up]), Position);
	Place(Pose, Node, End[Node]);
}

void FRig::SetRotation(FPose& Pose, int Node, const FRot& Rotation) const
{
	SetPlace(Pose, Node, Pose.Position(Node), Rotation);
}

// TrackRigObject.Track (TrackRigObject.cs:69). The one that follows in Update (the jets' holder) is a frame behind in the game; here it is not.
void FRig::Follow(FPose& Pose) const
{
	for (const FTrack& Track : Tracks)
	{
		FVec Position = Pose.Position(Track.Target);
		FRot Rotation = Pose.Rotation[Track.Target];
		if (Track.bKeepInitialOffset)
		{
			Rotation = Mul(Rotation, Track.OffsetRotation);
			const FVec Turned = Rotate(Rotation, Track.Offset);
			Position = { Position.X + Turned.X, Position.Y + Turned.Y, Position.Z + Turned.Z };
		}
		SetPlace(Pose, Track.Node, Position, Rotation);
	}
}

namespace
{
/** What the states have given one property of one object so far. Double: turns that all but cancel each other keep their digits. */
struct FMix
{
	double Value[4] = { 0, 0, 0, 0 };
	/** The share the layers above took. */
	double Used = 0.0;
	double Layer = 0.0;
};

FMix& MixOf(std::vector<FMix>& Mixes, int Node, int Kind)
{
	return Mixes[static_cast<std::size_t>(Node) * 3 + Kind];
}

FRot Single(const double* Q)
{
	return { static_cast<float>(Q[0]), static_cast<float>(Q[1]), static_cast<float>(Q[2]), static_cast<float>(Q[3]) };
}

bool Moves(const FState& State, int Node)
{
	return Node >= 0 && (State.Mask.empty() || State.Mask[Node]);
}
}

void FRig::Evaluate(const FClips& Clips, const FPlay* Plays, int NumPlays, FPose& Out) const
{
	Out.Local = RestPose.Local;
	Out.Rotation.resize(Nodes.size());
	Out.World.resize(Nodes.size());

	std::vector<const FPlay*> Order;
	for (int I = 0; I < NumPlays; ++I)
	{
		if (Plays[I].State && Plays[I].Weight > 0.0f)
		{
			Order.push_back(&Plays[I]);
		}
	}
	std::stable_sort(Order.begin(), Order.end(), [](const FPlay* A, const FPlay* B) { return A->State->Layer > B->State->Layer; });

	// Blended states: a layer takes its weights (at most 1 together) out of what the layers above it left, per property of each object; an
	// object that no state moves keeps its resting pose, one that is moved with less than 1 in all is moved fully
	std::vector<FMix> Mixes(Nodes.size() * 3);
	double Value[4];
	for (std::size_t First = 0; First < Order.size();)
	{
		std::size_t Last = First;
		while (Last < Order.size() && Order[Last]->State->Layer == Order[First]->State->Layer)
		{
			++Last;
		}
		for (int Pass = 0; Pass < 3; ++Pass)
		{
			for (std::size_t I = First; I < Last; ++I)
			{
				const FPlay& Play = *Order[I];
				const FState& State = *Play.State;
				if (State.bAdditive)
				{
					continue;
				}
				const FClip& Clip = Clips.Clips[State.Clip];
				const float Time = WrapTime(Play.Time, Clip.Length, State.WrapMode);
				for (std::size_t C = 0; C < Clip.Curves.size(); ++C)
				{
					const int Node = State.Targets[C];
					if (!Moves(State, Node))
					{
						continue;
					}
					FMix& Mix = MixOf(Mixes, Node, Clip.Curves[C].Kind);
					if (Pass == 0)
					{
						Mix.Layer += Play.Weight;
					}
					else if (Pass == 1)
					{
						const double Share = Play.Weight * (1.0 - Mix.Used) / std::max(Mix.Layer, 1.0);
						if (Share <= 0.0)
						{
							continue;
						}
						Sample(Clips, Clip.Curves[C], Time, Value);
						const bool bRotation = Clip.Curves[C].Kind == 0;
						const double Dot = bRotation ? Value[0] * Mix.Value[0] + Value[1] * Mix.Value[1] + Value[2] * Mix.Value[2] + Value[3] * Mix.Value[3] : 0.0;
						const double Signed = Dot < 0.0 ? -Share : Share;
						for (int V = 0; V < (bRotation ? 4 : 3); ++V)
						{
							Mix.Value[V] += Value[V] * Signed;
						}
					}
					else if (Mix.Layer > 0.0)
					{
						Mix.Used += (1.0 - Mix.Used) * std::min(Mix.Layer, 1.0);
						Mix.Layer = 0.0;
					}
				}
			}
		}
		First = Last;
	}
	for (std::size_t Node = 0; Node < Nodes.size(); ++Node)
	{
		FTrs& Local = Out.Local[Node];
		FMix* Mix = &Mixes[Node * 3];
		if (Mix[0].Used > 0.0)
		{
			Unit(Mix[0].Value);
			Local.Rotation = Single(Mix[0].Value);
		}
		for (int Kind = 1; Kind < 3; ++Kind)
		{
			if (Mix[Kind].Used > 0.0)
			{
				const double* V = Mix[Kind].Value;
				const double S = 1.0 / Mix[Kind].Used;
				(Kind == 1 ? Local.Position : Local.Scale) = { static_cast<float>(V[0] * S), static_cast<float>(V[1] * S), static_cast<float>(V[2] * S) };
			}
		}
	}

	// Additive states: the difference to the clip's first frame, on top of the blend
	double Start[4];
	for (const FPlay* Play : Order)
	{
		const FState& State = *Play->State;
		if (!State.bAdditive)
		{
			continue;
		}
		const FClip& Clip = Clips.Clips[State.Clip];
		const float Time = WrapTime(Play->Time, Clip.Length, State.WrapMode);
		for (std::size_t C = 0; C < Clip.Curves.size(); ++C)
		{
			const int Node = State.Targets[C];
			const FCurve& Curve = Clip.Curves[C];
			if (!Moves(State, Node) || Curve.Kind == 2)
			{
				continue;
			}
			Sample(Clips, Curve, Time, Value);
			Sample(Clips, Curve, 0.0f, Start);
			FTrs& Local = Out.Local[Node];
			const double W = Play->Weight;
			if (Curve.Kind == 0)
			{
				// Start^-1 * Value, the short way round, W of it
				double Turn[4] = { Start[3] * Value[0] - Start[0] * Value[3] - Start[1] * Value[2] + Start[2] * Value[1],
					Start[3] * Value[1] - Start[1] * Value[3] - Start[2] * Value[0] + Start[0] * Value[2],
					Start[3] * Value[2] - Start[2] * Value[3] - Start[0] * Value[1] + Start[1] * Value[0],
					Start[3] * Value[3] + Start[0] * Value[0] + Start[1] * Value[1] + Start[2] * Value[2] };
				const double Sign = Turn[3] < 0.0 ? -1.0 : 1.0;
				const double Sin = std::sqrt(Turn[0] * Turn[0] + Turn[1] * Turn[1] + Turn[2] * Turn[2]);
				const double Half = std::atan2(Sin, Turn[3] * Sign) * W;
				const double K = Sin > 1e-12 ? Sign * std::sin(Half) / Sin : 0.0;
				Turn[0] *= K, Turn[1] *= K, Turn[2] *= K;
				Turn[3] = std::cos(Half);
				Local.Rotation = Normalized(Mul(Local.Rotation, Single(Turn)));
			}
			else
			{
				Local.Position.X += static_cast<float>((Value[0] - Start[0]) * W);
				Local.Position.Y += static_cast<float>((Value[1] - Start[1]) * W);
				Local.Position.Z += static_cast<float>((Value[2] - Start[2]) * W);
			}
		}
	}

	Place(Out, 0, static_cast<int>(Nodes.size()));
	Follow(Out);
}

// ---- skinning

void Palette(const FSkin& Skin, const FPose& Pose, std::vector<FAffine>& Out)
{
	Out.resize(Skin.Bones.size());
	for (std::size_t I = 0; I < Skin.Bones.size(); ++I)
	{
		Out[I] = ToUnreal(Mul(Pose.World[Skin.Bones[I]], Skin.Bind[I]));
	}
}

void Deform(const FSkin& Skin, const std::vector<FAffine>& Matrices, int First, int Last, const float* Positions, const float* Normals, const float* Tangents,
	float* OutPositions, float* OutNormals, float* OutTangents)
{
	const auto Turn = [](const float (&M)[3][4], const float* V, float* To)
	{
		const float X = M[0][0] * V[0] + M[0][1] * V[1] + M[0][2] * V[2];
		const float Y = M[1][0] * V[0] + M[1][1] * V[1] + M[1][2] * V[2];
		const float Z = M[2][0] * V[0] + M[2][1] * V[1] + M[2][2] * V[2];
		const float Square = X * X + Y * Y + Z * Z;
		const float S = Square > 1e-20f ? 1.0f / std::sqrt(Square) : 0.0f;
		To[0] = X * S, To[1] = Y * S, To[2] = Z * S;
	};
	for (int V = First; V < Last; ++V)
	{
		const float* W = &Skin.Weights[static_cast<std::size_t>(V) * 4];
		const std::uint32_t* B = &Skin.Numbers[static_cast<std::size_t>(V) * 4];
		float M[3][4] = {};
		for (int I = 0; I < 4; ++I)
		{
			if (W[I] == 0.0f)
			{
				continue;
			}
			const FAffine& Bone = Matrices[B[I]];
			for (int R = 0; R < 3; ++R)
			{
				for (int C = 0; C < 4; ++C)
				{
					M[R][C] += Bone.M[R][C] * W[I];
				}
			}
		}
		const float* P = Positions + static_cast<std::size_t>(V) * 3;
		float* To = OutPositions + static_cast<std::size_t>(V) * 3;
		for (int R = 0; R < 3; ++R)
		{
			To[R] = M[R][0] * P[0] + M[R][1] * P[1] + M[R][2] * P[2] + M[R][3];
		}
		Turn(M, Normals + static_cast<std::size_t>(V) * 3, OutNormals + static_cast<std::size_t>(V) * 3);
		if (Tangents)
		{
			Turn(M, Tangents + static_cast<std::size_t>(V) * 3, OutTangents + static_cast<std::size_t>(V) * 3);
		}
	}
}
}
