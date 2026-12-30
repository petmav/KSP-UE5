#include "KspPartWindowHost.h"
#include "KspSettings.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "KspHudAssets.h"
#include "KspPartWindow.h"
#include "KspScreenLayers.h"
#include "KspSim.h"
#include "KspView.h"

namespace
{
	/** The button must be up again within this time, else it is a camera drag (UIPartActionController.cs:401). */
	constexpr double ClickSeconds = 0.2;
	/** Bit of the right button in FKspInputFrame's masks (Unity's mouse button 1). */
	constexpr uint32 RightButton = 1u << 1;

	/** The smaller root >= 0 of |O + t D|^2 = R^2 for a unit D, negative: none. */
	double RaySphere(const FVector& O, const FVector& D, double R)
	{
		const double B = FVector::DotProduct(O, D), C = O.SizeSquared() - R * R, Disc = B * B - C;
		if (Disc < 0.0)
		{
			return -1.0;
		}
		const double Root = FMath::Sqrt(Disc);
		return -B - Root >= 0.0 ? -B - Root : (-B + Root >= 0.0 ? 0.0 : -1.0);
	}

	double RayBox(const FVector& O, const FVector& D, const FVector& Half)
	{
		double Near = 0.0, Far = TNumericLimits<double>::Max();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (FMath::Abs(D[Axis]) < 1.0e-12)
			{
				if (FMath::Abs(O[Axis]) > Half[Axis])
				{
					return -1.0;
				}
				continue;
			}
			const double A = (-Half[Axis] - O[Axis]) / D[Axis], B = (Half[Axis] - O[Axis]) / D[Axis];
			Near = FMath::Max(Near, FMath::Min(A, B));
			Far = FMath::Min(Far, FMath::Max(A, B));
		}
		return Near <= Far ? Near : -1.0;
	}

	/** Capsule along Z: the cylinder's side, then the two end spheres. */
	double RayCapsule(const FVector& O, const FVector& D, double Radius, double Half)
	{
		double Best = -1.0;
		auto Take = [&Best](double T)
		{
			if (T >= 0.0 && (Best < 0.0 || T < Best))
			{
				Best = T;
			}
		};
		const double A = D.X * D.X + D.Y * D.Y, B = O.X * D.X + O.Y * D.Y, C = O.X * O.X + O.Y * O.Y - Radius * Radius;
		if (A > 1.0e-12 && B * B - A * C >= 0.0)
		{
			const double T = (-B - FMath::Sqrt(B * B - A * C)) / A;
			if (FMath::Abs(O.Z + T * D.Z) <= Half)
			{
				Take(T);
			}
		}
		Take(RaySphere(O - FVector(0.0, 0.0, Half), D, Radius));
		Take(RaySphere(O + FVector(0.0, 0.0, Half), D, Radius));
		return Best;
	}

	/**
	 * The convex hull of a point set, which has no faces: seen along the ray the points are flat (u, v) with a depth t, and the ray enters
	 * the hull at the lowest depth over (0, 0) of any triangle of points around it. Starts with one such triangle and swaps in the point
	 * farthest in front of its plane until there is none (the simplex method on three constraints).
	 */
	double RayHull(const FVector& O, const FVector& D, const TArray<FVector>& Points)
	{
		FVector U, V;
		D.FindBestAxisVectors(U, V);
		TArray<FVector> P;   // u, v, t
		P.Reserve(Points.Num());
		FVector2D Min(TNumericLimits<double>::Max()), Max(-TNumericLimits<double>::Max());
		for (const FVector& Point : Points)
		{
			const FVector R = Point - O;
			P.Emplace(FVector::DotProduct(R, U), FVector::DotProduct(R, V), FVector::DotProduct(R, D));
			Min = FVector2D::Min(Min, FVector2D(P.Last()));
			Max = FVector2D::Max(Max, FVector2D(P.Last()));
		}
		if (P.Num() < 3 || Min.X > 0.0 || Min.Y > 0.0 || Max.X < 0.0 || Max.Y < 0.0)
		{
			return -1.0;
		}
		auto Side = [](const FVector& A, const FVector& B, const FVector& C) { return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X); };
		const FVector Zero = FVector::ZeroVector;
		auto Around = [&](int32 A, int32 B, int32 C)
		{
			const double Area = Side(P[A], P[B], P[C]), Tolerance = 1.0e-9 * FMath::Abs(Area), Sign = Area < 0.0 ? -1.0 : 1.0;
			return Area != 0.0 && Sign * Side(P[A], P[B], Zero) >= -Tolerance && Sign * Side(P[B], P[C], Zero) >= -Tolerance &&
				Sign * Side(P[C], P[A], Zero) >= -Tolerance;
		};
		// the outline seen along the ray (monotone chain), then the triangle of its fan that holds (0, 0)
		TArray<int32> Order, Outline;
		for (int32 I = 0; I < P.Num(); ++I)
		{
			Order.Add(I);
		}
		Order.Sort([&P](int32 A, int32 B) { return P[A].X < P[B].X || (P[A].X == P[B].X && P[A].Y < P[B].Y); });
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const int32 First = Outline.Num();
			for (int32 K = 0; K < Order.Num(); ++K)
			{
				const int32 I = Order[Pass == 0 ? K : Order.Num() - 1 - K];
				while (Outline.Num() >= First + 2 && Side(P[Outline[Outline.Num() - 2]], P[Outline.Last()], P[I]) <= 0.0)
				{
					Outline.Pop();
				}
				Outline.Add(I);
			}
			Outline.Pop();   // the other chain starts with it
		}
		int32 T[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
		for (int32 K = 1; K + 1 < Outline.Num() && T[0] == INDEX_NONE; ++K)
		{
			if (Around(Outline[0], Outline[K], Outline[K + 1]))
			{
				T[0] = Outline[0];
				T[1] = Outline[K];
				T[2] = Outline[K + 1];
			}
		}
		if (T[0] == INDEX_NONE)
		{
			return -1.0;
		}
		double Depth = 0.0;
		for (int32 Round = 0; Round < 64; ++Round)
		{
			// the triangle's plane t = Depth + Gu u + Gv v
			const FVector E1 = P[T[1]] - P[T[0]], E2 = P[T[2]] - P[T[0]];
			const double Det = E1.X * E2.Y - E1.Y * E2.X;
			const double Gu = (E1.Z * E2.Y - E1.Y * E2.Z) / Det, Gv = (E1.X * E2.Z - E1.Z * E2.X) / Det;
			Depth = P[T[0]].Z - Gu * P[T[0]].X - Gv * P[T[0]].Y;
			int32 Front = INDEX_NONE;
			double Lowest = -1.0e-6;
			for (int32 I = 0; I < P.Num(); ++I)
			{
				const double Below = P[I].Z - (Depth + Gu * P[I].X + Gv * P[I].Y);
				if (Below < Lowest)
				{
					Lowest = Below;
					Front = I;
				}
			}
			if (Front == INDEX_NONE)
			{
				break;
			}
			if (Around(Front, T[1], T[2]))
			{
				T[0] = Front;
			}
			else if (Around(T[0], Front, T[2]))
			{
				T[1] = Front;
			}
			else if (Around(T[0], T[1], Front))
			{
				T[2] = Front;
			}
			else
			{
				break;   // rounding on an edge: the depth found so far
			}
		}
		return FMath::Max(Depth, 0.0);
	}
}

double FKspPartWindowHost::RayDistance(const FKspColliderProxy& Proxy, const FVector& Origin, const FVector& Direction)
{
	switch (Proxy.Kind)
	{
	case FKspColliderProxy::EKind::Box: return RayBox(Origin, Direction, Proxy.HalfExtents);
	case FKspColliderProxy::EKind::Sphere: return RaySphere(Origin, Direction, Proxy.Radius);
	case FKspColliderProxy::EKind::Capsule: return RayCapsule(Origin, Direction, Proxy.Radius, Proxy.HalfHeight);
	case FKspColliderProxy::EKind::ConvexHull: return RayHull(Origin, Direction, Proxy.HullPoints);
	}
	return -1.0;
}

uint32 FKspPartWindowHost::PickPart(const FKspSim& Sim, const FVector2D& Pixel, const FVector2D& ViewSize)
{
	const FKspCameraState& View = Sim.Camera();
	if (!View.bValid || View.bMapValid || ViewSize.X <= 0.0 || ViewSize.Y <= 0.0)
	{
		return 0;
	}
	// the camera looks along +X, Y right, Z up; the field of view is vertical
	const double Scale = 2.0 * FMath::Tan(0.5 * FMath::DegreesToRadians(double(View.VerticalFov))) / ViewSize.Y;
	const FVector Ray = View.Rotation.RotateVector(FVector(1.0, (Pixel.X - 0.5 * ViewSize.X) * Scale, (0.5 * ViewSize.Y - Pixel.Y) * Scale).GetSafeNormal());
	uint32 Best = 0;
	double Nearest = TNumericLimits<double>::Max();
	TArray<FKspColliderProxy> Proxies;
	for (const FKspPartState& Part : Sim.Parts())
	{
		if (Part.Flags & 1u)
		{
			continue;   // dead
		}
		Proxies.Reset();
		Sim.GetPartColliders(Part.Id, Proxies);
		const FTransform PartFrame(Part.Rotation, Part.Position);
		for (const FKspColliderProxy& Proxy : Proxies)
		{
			const FTransform Frame = Proxy.Frame * PartFrame;
			const double T = RayDistance(Proxy, Frame.InverseTransformPositionNoScale(View.Position), Frame.InverseTransformVectorNoScale(Ray));
			if (T >= 0.0 && T < Nearest)
			{
				Nearest = T;
				Best = Part.Id;
			}
		}
	}
	return Best;
}

bool FKspPartWindowHost::Project(const FVector& Point, const FVector& CameraAt, const FQuat& CameraRotation, double VerticalFov, double InAspect,
	FVector2D& OutFraction)
{
	// the inverse of PickPart's ray: the camera looks along +X, Y right, Z up
	const FVector Local = CameraRotation.UnrotateVector(Point - CameraAt);
	if (Local.X <= 0.0 || InAspect <= 0.0)
	{
		return false;
	}
	const double Span = 2.0 * FMath::Tan(0.5 * FMath::DegreesToRadians(VerticalFov));
	OutFraction = FVector2D(0.5 + Local.Y / Local.X / (Span * InAspect), 0.5 - Local.Z / Local.X / Span);
	return true;
}

void FKspPartWindowHost::HandleInput(const FKspInputFrame& Input, const FKspSim& Sim)
{
	if (Input.ScreenWidth > 0 && Input.ScreenHeight > 0)
	{
		Aspect = double(Input.ScreenWidth) / double(Input.ScreenHeight);
	}
	const FKspCameraState& View = Sim.Camera();
	if (!View.bValid || View.bMapValid || !Input.bHasFocus || Sim.IsMouseLookLocked())
	{
		ClickStart = -1.0;
		return;
	}
	const double Now = double(Input.RealTimeSinceStartup);
	if ((Input.MouseButtonsDown & RightButton) && !Input.bUiHoverLock)
	{
		ClickStart = Now;
	}
	if (ClickStart >= 0.0 && Now - ClickStart > ClickSeconds)
	{
		ClickStart = -1.0;
	}
	if (ClickStart < 0.0 || !(Input.MouseButtonsUp & RightButton))
	{
		return;
	}
	ClickStart = -1.0;
	if (Input.bUiHoverLock)
	{
		return;
	}
	const FVector2D Size(Input.ScreenWidth, Input.ScreenHeight);
	const FVector2D Pixel(Input.MousePosition.X, Size.Y - Input.MousePosition.Y);   // Unity's origin is the lower left corner
	// GameSettings.MODIFIER_KEY, KeyCode.LeftAlt and RightAlt by default (GameSettings.cs:1354)
	TArray<int32, TInlineAllocator<2>> Modifier;
	if (!FKspSettings::KeyCodes(TEXT("MODIFIER_KEY"), Modifier))
	{
		Modifier = { 308, 307 };
	}
	const bool bModifier = Modifier.ContainsByPredicate([&Input](int32 Code) { return Input.KeysHeld.Contains(Code); });
	if (const uint32 Part = PickPart(Sim, Pixel, Size))
	{
		Open(Part, Pixel / Size, bModifier);
	}
	else if (!bModifier)
	{
		Deselect();
	}
}

void FKspPartWindowHost::Open(uint32 InPartId, const FVector2D& ViewFraction, bool bKeepOthers)
{
	if (!bKeepOthers)
	{
		Deselect();
	}
	if (Windows.ContainsByPredicate([InPartId](const TSharedPtr<FOpenWindow>& W) { return W->PartId == InPartId; }))
	{
		return;
	}
	const TSharedRef<FOpenWindow> Window = MakeShared<FOpenWindow>();
	Window->PartId = InPartId;
	// The window goes beside the part once it is drawn (Update). Without a view to project the part into it goes beside the pointer, every
	// other one to its left
	Window->bLeft = Windows.Num() % 2 == 1;
	Window->Fraction = ViewFraction + FVector2D(Window->bLeft ? -0.02 : 0.02, 0.0);
	Windows.Add(Window);
}

void FKspPartWindowHost::Deselect()
{
	for (int32 I = Windows.Num() - 1; I >= 0; --I)
	{
		if (!Windows[I]->Widget || !Windows[I]->Widget->IsPinned())
		{
			RemoveWidget(*Windows[I]);
			Windows.RemoveAt(I);
		}
	}
}

void FKspPartWindowHost::Close()
{
	for (const TSharedPtr<FOpenWindow>& Window : Windows)
	{
		RemoveWidget(*Window);
	}
	Windows.Reset();
}

void FKspPartWindowHost::RemoveWidget(FOpenWindow& Window)
{
	if (Window.bInViewport && Window.Widget && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Window.Widget.ToSharedRef());
	}
	Window.bInViewport = false;
}

bool FKspPartWindowHost::IsPointerOver() const
{
	return Windows.ContainsByPredicate([](const TSharedPtr<FOpenWindow>& W) { return W->Widget && W->bInViewport && W->Widget->IsPointerOver(); });
}

TSharedPtr<SKspPartWindow> FKspPartWindowHost::GetWindow(uint32 OfPart) const
{
	const TSharedPtr<FOpenWindow>* Window = Windows.FindByPredicate([OfPart](const TSharedPtr<FOpenWindow>& W) { return W->PartId == OfPart; });
	return Window ? (*Window)->Widget : nullptr;
}

TArray<uint32> FKspPartWindowHost::GetOpenParts() const
{
	TArray<uint32> Out;
	for (const TSharedPtr<FOpenWindow>& Window : Windows)
	{
		Out.Add(Window->PartId);
	}
	return Out;
}

void FKspPartWindowHost::MakeWidget(FOpenWindow& Window, const FKspHudAssets* Assets)
{
	// the clicks are kept for the next Update: a command or a closing window must not come from inside a widget's own handler.
	// The entry outlives its widget's clicks: both go together, outside of the handlers.
	FOpenWindow* W = &Window;
	SAssignNew(Window.Widget, SKspPartWindow, Assets).CanPin(true)
		.OnPressed_Lambda([W](int32 Module, const FString& Name) { W->Pressed.Emplace(Module, Name); })
		.OnField_Lambda([W](int32 Module, const FString& Name, double Value, bool bClick)
		{
			// a dragged slider asks many times between two frames: the last value per field is what it asks for;
			// every click of a cycle button is one
			FFieldChange* Change = bClick ? nullptr
				: W->Changes.FindByPredicate([&](const FFieldChange& C) { return C.ModuleIndex == Module && C.Name == Name; });
			(Change ? *Change : W->Changes.Add_GetRef({ Module, Name, 0.0 })).Value = Value;
		})
		.OnColour_Lambda([W](int32 Module, const FLinearColor& Colour) { W->Colours.Add(Module, Colour); })
		.OnFlow_Lambda([W](const FString& Name, bool bOpen) { W->Flows.Emplace(Name, bOpen); })
		.OnTransfer_Lambda([W](const FString& Name, int32 Direction) { W->Transfers.Emplace(Name, Direction); })
		.OnClosed_Lambda([W]() { W->bCloseRequested = true; });
	Window.Widget->SetPosition(Window.Fraction, Window.bLeft);
	// GameSettings.GetFireworkPresetColors: "r, g, b, a" each
	TArray<FLinearColor> Presets;
	for (const TCHAR* Name : { TEXT("GREEN"), TEXT("LIGHT_BLUE"), TEXT("BLUE"), TEXT("PURPLE"), TEXT("PINK") })
	{
		TArray<FString> Parts;
		FKspGame::GetSetting(FString(TEXT("COLOR_FIREWORK_PRESET_")) + Name).ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() >= 3)
		{
			Presets.Emplace(FCString::Atof(*Parts[0].TrimStartAndEnd()), FCString::Atof(*Parts[1].TrimStartAndEnd()), FCString::Atof(*Parts[2].TrimStartAndEnd()));
		}
	}
	Window.Widget->SetPresets(Presets);
}

void FKspPartWindowHost::Update(UWorld* World, FKspSim& Sim, const FKspHudAssets* Assets)
{
	for (int32 I = Windows.Num() - 1; I >= 0; --I)
	{
		const FKspPartState* Part = Sim.Parts().FindByPredicate([Id = Windows[I]->PartId](const FKspPartState& P) { return P.Id == Id; });
		if (Windows[I]->bCloseRequested || !Part || (Part->Flags & 1u))
		{
			RemoveWidget(*Windows[I]);
			Windows.RemoveAt(I);
		}
	}
	// every frame, not only on a change: a loaded save has the same part ids, and core's list starts empty with it
	if (!Windows.IsEmpty() || bTold)
	{
		Sim.SetPartWindows(GetOpenParts());
		bTold = !Windows.IsEmpty();
	}
	const FKspCameraState& View = Sim.Camera();
	const bool bMap = View.bValid && View.bMapValid;
	TArray<FKspPartResourceRow> Resources;
	for (const TSharedPtr<FOpenWindow>& Entry : Windows)
	{
		FOpenWindow& Window = *Entry;
		for (const TPair<int32, FString>& Press : Window.Pressed)
		{
			Sim.PressPartEvent(Window.PartId, Press.Key, Press.Value);
		}
		Window.Pressed.Reset();
		for (const TPair<FString, bool>& Flow : Window.Flows)
		{
			Sim.SetPartResourceFlow(Window.PartId, Flow.Key, Flow.Value);
		}
		Window.Flows.Reset();
		for (const TPair<FString, int32>& Transfer : Window.Transfers)
		{
			Sim.TransferResource(Window.PartId, Transfer.Key, Transfer.Value);
		}
		Window.Transfers.Reset();
		for (const FFieldChange& Change : Window.Changes)
		{
			Sim.SetPartField(Window.PartId, Change.ModuleIndex, Change.Name, Change.Value);
		}
		Window.Changes.Reset();
		for (const TPair<int32, FLinearColor>& Picked : Window.Colours)
		{
			Sim.SetPartColor(Window.PartId, Picked.Key, Picked.Value);
		}
		Window.Colours.Reset();
		if (!Assets || bMap)
		{
			RemoveWidget(Window);   // back when the flight view is
			continue;
		}
		if (!Window.Widget)
		{
			MakeWidget(Window, Assets);
		}
		TArray<FKspPartWindowItem> Items;
		Sim.ReadPartWindow(Window.PartId, Items);
		Sim.ReadPartResources(Window.PartId, Resources);
		if (const FKspLamp* Lamp = Sim.Lamps().FindByPredicate([Id = Window.PartId](const FKspLamp& L) { return L.PartId == Id; }))
		{
			Window.Widget->SetColour(Lamp->Color);
		}
		Window.Widget->Update(Sim.PartTitle(Window.PartId), Items, Resources);
		if (Extra)
		{
			Window.Widget->SetExtra(Extra(Window.PartId));
		}
		if (!Window.bPlaced)
		{
			Window.bPlaced = true;
			const FKspPartState* Part = Sim.Parts().FindByPredicate([Id = Window.PartId](const FKspPartState& P) { return P.Id == Id; });
			const FKspCameraState& Camera = Sim.Camera();
			FVector2D At;
			if (Part && Camera.bValid && Project(Part->Position, Camera.Position, Camera.Rotation, Camera.VerticalFov, Aspect, At))
			{
				// UIPartActionWindow.cs:1924: right of a part that is right of the screen's middle, else left; KSP draws lots for a part in the
				// middle, here it goes right. A second window on that side takes the other, or a stack of tanks would cover itself (own)
				bool bRight = At.X > 0.5 - 0.001;
				if (Windows.ContainsByPredicate([&](const TSharedPtr<FOpenWindow>& W)
					{
						return W.Get() != &Window && W->bPlaced && W->Widget && W->Widget->IsRightOfPart() == bRight;
					}))
				{
					bRight = !bRight;
				}
				Window.Widget->SetBeside(At, bRight);
			}
		}
		if (!Window.bInViewport && World->GetFirstPlayerController() && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport)
		{
			GEngine->GameViewport->AddViewportWidgetContent(Window.Widget.ToSharedRef(), KspScreenLayer::PartWindows);
			Window.bInViewport = true;
		}
	}
}
