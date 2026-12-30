#include "KspMapView.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSceneFlow.h"
#include "KspUiLog.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace
{
	/**
	 * PatchRendering draws its 48 samples (PatchedConicRenderer.patchSamples) as a spline, VectorLine.MakeSpline over 4 interpolations
	 * each (PatchRendering.cs:557). Vectrosity is not decompiled: a Catmull-Rom spline, closed for a whole orbit that ends where it began.
	 */
	TArray<FVector> SplinePoints(const TArray<FVector>& In, bool bFinal)
	{
		constexpr int32 Steps = FKspMapLine::SplineSteps;
		const int32 N = In.Num();
		if (N < 3)
		{
			return {};
		}
		double Longest = 0.0;
		for (int32 I = 0; I + 1 < N; ++I)
		{
			Longest = FMath::Max(Longest, FVector::Dist(In[I], In[I + 1]));
		}
		const bool bClosed = bFinal && FVector::Dist(In[0], In[N - 1]) <= 1.5 * Longest;
		const auto At = [&In, N, bClosed](int32 I) { return In[bClosed ? ((I % N) + N) % N : FMath::Clamp(I, 0, N - 1)]; };
		TArray<FVector> Out;
		Out.Reserve(N * Steps + 1);
		for (int32 I = 0; I < (bClosed ? N : N - 1); ++I)
		{
			const FVector P0 = At(I - 1), P1 = At(I), P2 = At(I + 1), P3 = At(I + 2);
			for (int32 S = 0; S < Steps; ++S)
			{
				const double T = double(S) / Steps, T2 = T * T, T3 = T2 * T;
				Out.Add(0.5 * (2.0 * P1 + (P2 - P0) * T + (2.0 * P0 - 5.0 * P1 + 4.0 * P2 - P3) * T2 + (3.0 * P1 - P0 - 3.0 * P2 + P3) * T3));
			}
		}
		Out.Add(At(bClosed ? N : N - 1));
		return Out;
	}

	/** ScaledSpace.InverseScaleFactor's reciprocal (ScaledSpace.cs:16): world metres per scaled unit; positions here are in cm. */
	constexpr double ScaleFactor = 6000.0;
	/** ASSUMPTION: the gizmo's handle length on screen (the ManeuverGizmo prefab's geometry is not extracted). */
	constexpr double HandlePixels = 60.0;
	/** ManeuverGizmoHandle.maxPullScale, minValueLimit, maxValueLimit (ManeuverGizmoHandle.cs). */
	constexpr double MaxPullScale = 2.0, MinDrag = -0.25, MaxDrag = 1.0;
	/** ManeuverGizmoBase.sensitivity and multiplier (ManeuverGizmoBase.cs:52, :54; the C# field values). */
	constexpr double DragSensitivity = 2.0, DragMultiplier = 5.0;
	constexpr double PickPixels = 8.0;

	/** A Unity colour (sRGB) as Slate takes it. */
	FLinearColor Srgb(float R, float G, float B, float A = 1.0f)
	{
		FLinearColor Out = FLinearColor::FromSRGBColor(FColor(uint8(FMath::RoundToInt(R * 255.0f)), uint8(FMath::RoundToInt(G * 255.0f)),
			uint8(FMath::RoundToInt(B * 255.0f))));
		Out.A = A;
		return Out;
	}

	/** OrbitRenderer.Start's vessel colour 0.71 grey, orbit = half of it (OrbitRenderer.cs:16, OrbitRendererBase.cs:256). */
	constexpr float VesselGrey = 0.71f;
	/** OrbitRendererBase's field default for a body whose prefab colour was not extracted (OrbitRendererBase.cs:85, :87). */
	constexpr float BodyGrey = 0.5f;
	/** XKCDColors.ElectricLime: the focused orbit (OrbitRenderer.cs GetOrbitColour). */
	FLinearColor Lime(float A = 1.0f) { return Srgb(0.6588235f, 1.0f, 0.01568628f, A); }

	double SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B, double& OutT)
	{
		const FVector2D D = B - A;
		const double Len2 = D.SizeSquared();
		OutT = Len2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, D) / Len2, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + D * OutT);
	}

	/** Mean anomaly of a true anomaly on an ellipse. */
	double MeanAnomaly(double TrueAnomaly, double E)
	{
		const double Ecc = 2.0 * FMath::Atan2(FMath::Sqrt(1.0 - E) * FMath::Sin(0.5 * TrueAnomaly), FMath::Sqrt(1.0 + E) * FMath::Cos(0.5 * TrueAnomaly));
		return Ecc - E * FMath::Sin(Ecc);
	}
}

const TCHAR* KspMapVesselSprite(int32 VesselType)
{
	switch (VesselType)
	{
	case KspVesselType::Debris: return TEXT("OrbitIcons_Debris");                                   // 7
	case KspVesselType::SpaceObject: return TEXT("OrbitIcons_SpaceObj");                            // 21
	case KspVesselType::Probe: return TEXT("OrbitIcons_Probe");                                     // 18
	case KspVesselType::Relay: return TEXT("OrbitIcons_CommunicationsRelay");                       // 24
	case KspVesselType::Rover: return TEXT("OrbitIcons_Rover");                                     // 19
	case KspVesselType::Lander: return TEXT("OrbitIcons_Lander");                                   // 14
	case KspVesselType::Ship: return TEXT("OrbitIcons_Ship");                                       // 20
	case KspVesselType::Plane: return TEXT("OrbitIcons_Aircraft");                                  // 23
	case KspVesselType::Station: return TEXT("OrbitIcons_SpaceStation");                            // 0
	case KspVesselType::Base: return TEXT("OrbitIcons_Base");                                       // 5
	case KspVesselType::Eva: return TEXT("OrbitIcons_Kerbal");                                      // 13
	case KspVesselType::Flag: return TEXT("OrbitIcons_Flag");                                       // 11
	case KspVesselType::DeployedScienceController: return TEXT("OrbitIcons_DeployedScience");       // 28
	default: return TEXT("OrbitIcons_Unknown");                                                     // 22
	}
}

void SKspMapView::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnCommand = Args._OnCommand;
	OnMenu = Args._OnMenu;
}

FVector SKspMapView::ToScaled(const FVector& Core) const
{
	return FKspAxis::PositionToUe(Core) / ScaleFactor;
}

const FKspBodyState* SKspMapView::Body(int32 Id) const
{
	return Frame.Bodies.FindByPredicate([Id](const FKspBodyState& B) { return B.Id == Id; });
}

const FKspMapNode* SKspMapView::FindNode(FName NodeTag) const
{
	return NodeList.FindByPredicate([NodeTag](const FKspMapNode& N) { return N.Tag == NodeTag; });
}

bool SKspMapView::Project(const FVector& World, const FVector2D& ViewSize, FVector2D& Out) const
{
	const FVector Local = Frame.CameraRotation.UnrotateVector(World - Frame.CameraPosition);
	// !(>) also drops NaN: core gives a NaN apoapsis for some wreckage orbits, and a NaN position would pass every distance test and take all clicks
	if (!(Local.X > 1.0e-3))
	{
		return false;
	}
	const double Focal = 0.5 * ViewSize.Y / FMath::Tan(0.5 * FMath::DegreesToRadians(Frame.VerticalFov));
	Out = 0.5 * ViewSize + FVector2D(Local.Y, -Local.Z) * (Focal / Local.X);
	return !Out.ContainsNaN();
}

bool SKspMapView::Occluded(const FVector& World) const
{
	const FVector Ray = World - Frame.CameraPosition;
	const double Length = Ray.Size();
	if (Length <= 0.0)
	{
		return false;
	}
	const FVector Dir = Ray / Length;
	for (const FKspBodyState& B : Frame.Bodies)
	{
		const FVector Centre = B.Position / ScaleFactor - Frame.CameraPosition;
		const double Radius = B.Radius * FKspAxis::CmPerMetre / ScaleFactor;
		const double Along = FVector::DotProduct(Centre, Dir);
		// hidden only when the sphere's near surface is in front of the point
		const double Miss2 = Centre.SizeSquared() - Along * Along;
		if (Along > 0.0 && Miss2 < Radius * Radius && Along - FMath::Sqrt(Radius * Radius - Miss2) < Length * (1.0 - 1.0e-6))
		{
			return true;
		}
	}
	return false;
}

void SKspMapView::Update(const FKspMapFrame& InFrame)
{
	if (InFrame.ActiveVesselId != Frame.ActiveVesselId)
	{
		// the nodes and the orbit clicked before belong to the vessel left
		Selected = INDEX_NONE;
		DragHandle.Reset();
		Menu.Reset();
	}
	Frame = InFrame;
	if (Selected >= Frame.Data.Maneuvers.Num())
	{
		Selected = INDEX_NONE;
		DragHandle.Reset();
	}
	BuildLines();
	BuildNodes();
	BuildTargetMarkers();
	BuildExtras();
	BuildGizmo(LastViewSize);
	// ManeuverGizmoHandle.OnMouseDrag + ManeuverGizmoBase.On*Update: once a frame while the handle is held
	if (DragHandle && Selected != INDEX_NONE)
	{
		const double Drag = FVector2D::DotProduct(Pointer - GrabAt, DragHandle->Axis);
		const double Value = FMath::Clamp(Drag / (HandlePixels * MaxPullScale), MinDrag, MaxDrag);
		const double Delta = FMath::Pow(FMath::Abs(Value), DragSensitivity) * DragMultiplier * FMath::Sign(Value);
		if (Delta != 0.0)
		{
			const double NewValue = Frame.Data.Maneuvers[Selected].DeltaV[DragHandle->Component] + DragHandle->Sign * Delta;
			OnCommand.ExecuteIfBound(KspCommand::ManeuverSetDv, Selected, DragHandle->Component, NewValue);
		}
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SKspMapView::BuildLines()
{
	LineList.Reset();
	// CommNetUI: each link from dark red to green by its strength to the power 1.5 (CommNetUI.cs:28-34, :295-365)
	for (int32 I = 0; I < Frame.CommLines.Num(); ++I)
	{
		const FKspCommNetLine& Net = Frame.CommLines[I];
		FKspMapLine& Line = LineList.AddDefaulted_GetRef();
		Line.Tag = FName(*FString::Printf(TEXT("commnet_%d"), I));
		const float Strength = FMath::Pow(float(FMath::Clamp(Net.Strength, 0.0, 1.0)), 1.5f);
		Line.Color = FLinearColor::FromSRGBColor(FLinearColor(FMath::Lerp(Frame.CommLowBrightness, 0.0f, Strength), Strength, 0.0f, 1.0f).ToFColor(false));
		// scaled space: one unit is 6000 m and 100 Unreal units; in pieces, so that the part behind the camera is cut off alone
		for (int32 Piece = 0; Piece <= 32; ++Piece)
		{
			Line.Points.Add(FMath::Lerp(Net.From, Net.To, Piece / 32.0) / 6000.0);
		}
	}
	const int32 BodyCount = Frame.Bodies.Num();
	const int32 Target = Frame.Data.TargetIndex;
	// the focused vessel: the target list is the bodies, then the loaded vessels in the snapshot's order
	const int32 FocusedVessel = Frame.Vessels.IsValidIndex(Target - BodyCount) ? Frame.Vessels[Target - BodyCount].Id : 0;
	const int32 FocusedBody = Target >= 0 && Target < BodyCount ? Target : INDEX_NONE;

	for (const FKspOrbitLine& O : Frame.Data.Orbits)
	{
		const bool bVessel = O.BodyId < 0;
		// OrbitRenderer.GetActive: also false for a vessel whose conic patches are drawn instead
		// except a debris vessel's under the pointer: KSP draws that one (GetActive's !isDebris || mouseOver, OrbitRenderer.cs:71-73)
		const bool bDebrisUnderPointer = bVessel && O.VesselType == KspVesselType::Debris && O.VesselId != FocusedVessel && O.bIconVisible &&
			Hovered == FName(*FString::Printf(TEXT("node_vessel_%d"), O.VesselId));
		if ((!O.bLineActive && !bDebrisUnderPointer) || O.LineOpacity <= 0.0f)
		{
			continue;
		}
		const bool bFocused = bVessel ? O.VesselId == FocusedVessel : O.BodyId == FocusedBody;
		const FName LineTag(*(bVessel ? FString::Printf(TEXT("orbit_vessel_%d"), O.VesselId) : FString::Printf(TEXT("orbit_body_%d"), O.BodyId)));
		FKspMapLine& Line = LineList.AddDefaulted_GetRef();
		Line.Tag = LineTag;
		const float Grey = (bVessel ? VesselGrey : BodyGrey) * 0.5f;
		Line.Color = bFocused ? Lime(O.LineOpacity) : Srgb(Grey, Grey, Grey, O.LineOpacity);
		for (int32 I = 0; I <= O.DrawEnd && I < O.Points.Num(); ++I)
		{
			Line.Points.Add(ToScaled(O.Points[I]));
		}
	}
	for (const FKspPatch& P : Frame.Data.Patches)
	{
		if (!P.bVisible)
		{
			continue;
		}
		FKspMapLine& Line = LineList.AddDefaulted_GetRef();
		Line.Tag = FName(*FString::Printf(TEXT("%s_%d"), P.bFlightPlan ? TEXT("plan") : TEXT("patch"), P.Index));
		// PatchRendering.patchColor = half the node colour; MapView's patchColors are a prefab value that is not extracted: the
		// vessel's grey stands in (ue5/STATUS.md "Map view slice")
		Line.Color = Srgb(VesselGrey * 0.5f, VesselGrey * 0.5f, VesselGrey * 0.5f);
		Line.bDashed = P.bFlightPlan;
		for (const FVector& Point : P.Points)
		{
			Line.Points.Add(ToScaled(Point));
		}
		Line.Curve = SplinePoints(Line.Points, P.EndTransition == KspTransition::Final);
	}
}

void SKspMapView::BuildNodes()
{
	NodeList.Reset();
	const int32 BodyCount = Frame.Bodies.Num();
	auto Add = [this](const FString& Name, const FVector& Position, const TCHAR* Sprite, const FString& Caption, const FLinearColor& Color,
		float Size) -> FKspMapNode&
	{
		FKspMapNode& Node = NodeList.AddDefaulted_GetRef();
		Node.Tag = FName(*Name);
		Node.Position = Position;
		Node.Sprite = Sprite;
		Node.Caption = Caption;
		Node.Color = Color;
		Node.PixelSize = Size;
		Node.bCaptionShown = !Caption.IsEmpty() && (Frame.bAllCaptions || Hovered == Node.Tag || Pinned.Contains(Node.Tag));
		return Node;
	};
	const FLinearColor VesselNode = Srgb(VesselGrey, VesselGrey, VesselGrey);
	for (const FKspBodyState& B : Frame.Bodies)
	{
		const FString Name = Frame.Data.TargetNames.IsValidIndex(B.Id) && B.Id < BodyCount ? Frame.Data.TargetNames[B.Id] : FString();
		Add(FString::Printf(TEXT("node_body_%d"), B.Id), B.Position / ScaleFactor, TEXT("OrbitIcons_CB"), Name,
			Srgb(BodyGrey, BodyGrey, BodyGrey), 24.0f).TargetIndex = B.Id;
		NodeList.Last().BodyId = B.Id;
		NodeList.Last().MenuKind = KspMapMenu::Body;
		NodeList.Last().MenuId = B.Id;
	}
	for (int32 K = 0; K < Frame.Vessels.Num(); ++K)
	{
		const FKspVesselState& V = Frame.Vessels[K];
		const FKspOrbitLine* O = Frame.Data.Orbits.FindByPredicate([&V](const FKspOrbitLine& L) { return L.BodyId < 0 && L.VesselId == V.Id; });
		if (O && !O->bIconVisible)
		{
			continue;   // filtered out by its type
		}
		const bool bFocused = Frame.Data.TargetIndex == BodyCount + K;
		Add(FString::Printf(TEXT("node_vessel_%d"), V.Id), V.Com / ScaleFactor, KspMapVesselSprite(V.VesselType),
			O ? O->CaptionLine1 + TEXT("\n") + O->CaptionLine2 : FString(), bFocused ? Lime() : VesselNode, 32.0f).TargetIndex = BodyCount + K;
		NodeList.Last().VesselId = V.Id;
		NodeList.Last().MenuKind = KspMapMenu::Vessel;
		NodeList.Last().MenuId = V.Id;
		if (O && !(V.Id == Frame.ActiveVesselId && !Frame.Data.Patches.IsEmpty()))
		{
			const FLinearColor Color = bFocused ? Lime() : VesselNode;
			if (O->bApVisible)
			{
				Add(FString::Printf(TEXT("node_ap_%d"), V.Id), ToScaled(O->Ap), TEXT("OrbitIcons_Ap"), O->ApCaption, Color, 32.0f);
			}
			if (O->bPeVisible)
			{
				Add(FString::Printf(TEXT("node_pe_%d"), V.Id), ToScaled(O->Pe), TEXT("OrbitIcons_Pe"), O->PeCaption, Color, 32.0f);
			}
		}
	}
	for (const FKspPatch& P : Frame.Data.Patches)
	{
		if (!P.bVisible)
		{
			continue;
		}
		const FString Suffix = FString::Printf(TEXT("%s_%d"), P.bFlightPlan ? TEXT("plan") : TEXT("patch"), P.Index);
		if (P.NodesVisible & KspPatchNode::Ap)
		{
			Add(TEXT("node_ap_") + Suffix, ToScaled(P.Ap), TEXT("OrbitIcons_Ap"), P.ApCaption, VesselNode, 32.0f);
		}
		if (P.NodesVisible & KspPatchNode::Pe)
		{
			Add(TEXT("node_pe_") + Suffix, ToScaled(P.Pe), TEXT("OrbitIcons_Pe"), P.PeCaption, VesselNode, 32.0f);
		}
		if (P.NodesVisible & KspPatchNode::End)
		{
			const TCHAR* Icon = P.EndTransition == KspTransition::Encounter ? TEXT("OrbitIcons_Encounter")
				: P.EndTransition == KspTransition::Impact ? TEXT("OrbitIcons_Impact") : TEXT("OrbitIcons_Escape");
			Add(TEXT("node_end_") + Suffix, ToScaled(P.End), Icon, P.EndCaption, VesselNode, 24.0f);
		}
		if (P.NodesVisible & KspPatchNode::RefBody)
		{
			Add(TEXT("node_refbody_") + Suffix, ToScaled(P.RefBody), TEXT("OrbitIcons_CB"), P.RefBodyCaption, VesselNode, 20.0f);
		}
	}
	// a maneuver node is where the flight plan patch it starts begins (the maneuver view has no position)
	for (int32 I = 0; I < Frame.Data.Maneuvers.Num(); ++I)
	{
		const double Ut = Frame.Data.Maneuvers[I].Ut;
		const FKspPatch* After = Frame.Data.Patches.FindByPredicate([Ut](const FKspPatch& P)
		{
			return P.bFlightPlan && P.StartTransition == KspTransition::Maneuver && FMath::Abs(P.StartUt - Ut) < 1.0e-3;
		});
		if (After)
		{
			Add(FString::Printf(TEXT("node_maneuver_%d"), I), ToScaled(After->Start), TEXT("OrbitIcons_Maneuver"), FString(), FLinearColor::White, 32.0f)
				.Maneuver = I;
		}
	}
}

void SKspMapView::BuildTargetMarkers()
{
	// the pictures by marker kind (MapNode.cs:834-849)
	static const TCHAR* const Sprites[] = { TEXT("OrbitIcons_AN"), TEXT("OrbitIcons_DN"), TEXT("OrbitIcons_ApproachOwn"),
		TEXT("OrbitIcons_ApproachTarget"), TEXT("OrbitIcons_ApproachOwn"), TEXT("OrbitIcons_ApproachTarget"), TEXT("OrbitIcons_ApproachOwn"),
		TEXT("OrbitIcons_ApproachTarget") };
	const FLinearColor Color = Srgb(VesselGrey, VesselGrey, VesselGrey);
	for (const FKspTargetMarkerView& Marker : Frame.Data.Target.Markers)
	{
		FKspMapNode& Node = NodeList.AddDefaulted_GetRef();
		Node.Tag = FName(*FString::Printf(TEXT("target_%d"), Marker.Kind));
		Node.Position = ToScaled(Marker.Position);
		Node.Sprite = Marker.Kind >= 0 && Marker.Kind < int32(UE_ARRAY_COUNT(Sprites)) ? Sprites[Marker.Kind] : TEXT("OrbitIcons_Unknown");
		for (const FString& Line : Marker.Text)
		{
			if (!Line.IsEmpty())
			{
				Node.Caption += (Node.Caption.IsEmpty() ? TEXT("") : TEXT("\n")) + Line;
			}
		}
		Node.Color = Color;
		Node.bCaptionShown = !Node.Caption.IsEmpty() && (Frame.bAllCaptions || Hovered == Node.Tag || Pinned.Contains(Node.Tag));
		if (Marker.bLine)
		{
			// a dotted line needs points to put its gaps between
			constexpr int32 Pieces = 32;
			FKspMapLine& Line = LineList.AddDefaulted_GetRef();
			Line.Tag = FName(*FString::Printf(TEXT("target_line_%d"), Marker.Kind));
			Line.Color = Color;
			Line.bDashed = true;
			for (int32 I = 0; I <= Pieces; ++I)
			{
				Line.Points.Add(FMath::Lerp(Node.Position, ToScaled(Marker.LineEnd), double(I) / double(Pieces)));
			}
		}
	}
}

bool SKspMapView::IsAddMenuOpen() const
{
	return Menu.ContainsByPredicate([](const FKspMapMenuEntry& Entry) { return Entry.Command == KspCommand::ManeuverAdd; });
}

int32 SKspMapView::MenuEntryAt(const FVector2D& At) const
{
	const FVector2D Local = At - MenuPosition;
	const int32 Row = Local.Y >= 0.0 ? int32(Local.Y / MenuRow) : INDEX_NONE;
	return Local.X >= 0.0 && Local.X <= MenuWidth && Menu.IsValidIndex(Row) ? Row : INDEX_NONE;
}

void SKspMapView::BuildExtras()
{
	auto Add = [this](const FString& Name, const FVector& Position, const FString& Sprite, const FString& Caption, const FLinearColor& Color,
		float Size) -> FKspMapNode&
	{
		FKspMapNode& Node = NodeList.AddDefaulted_GetRef();
		Node.Tag = FName(*Name);
		Node.Position = Position;
		Node.Sprite = Sprite;
		Node.Caption = Caption;
		Node.Color = Color;
		Node.PixelSize = Size;
		Node.bCaptionShown = !Caption.IsEmpty() && (Frame.bAllCaptions || Hovered == Node.Tag || Pinned.Contains(Node.Tag));
		return Node;
	};
	// ContractOrbitRenderer.cs: the orbit in the contract's colour with its apsides and nodes; one not yet accepted is drawn thinner
	for (int32 K = 0; K < Frame.Extras.Orbits.Num(); ++K)
	{
		const FKspContractOrbit& O = Frame.Extras.Orbits[K];
		FKspMapLine& Line = LineList.AddDefaulted_GetRef();
		Line.Tag = FName(*FString::Printf(TEXT("contract_orbit_%d"), K));
		Line.Color = O.Color.CopyWithNewOpacity(O.bActive ? 1.0f : 0.5f);
		Line.bDashed = !O.bActive;
		for (const FVector& Point : O.Points)
		{
			Line.Points.Add(ToScaled(Point));
		}
		auto Mark = [&](const TCHAR* What, const FVector& At, const TCHAR* Sprite, const FString& Caption)
		{
			Add(FString::Printf(TEXT("node_contract_%s_%d"), What, K), ToScaled(At), Sprite, Caption, O.Color, 28.0f).TextColor = O.Color;
		};
		Mark(TEXT("ap"), O.Ap, TEXT("OrbitIcons_Ap"), O.ApCaption);
		Mark(TEXT("pe"), O.Pe, TEXT("OrbitIcons_Pe"), O.PeCaption);
		if (O.bAnVisible)
		{
			Mark(TEXT("an"), O.An, TEXT("OrbitIcons_AN"), O.AnCaption);
			Mark(TEXT("dn"), O.Dn, TEXT("OrbitIcons_DN"), O.DnCaption);
		}
	}
	// SiteNode.cs and FinePrint/Waypoint.cs: the sites and the waypoints over everything else of the map
	for (const FKspMapSite& S : Frame.Extras.Sites)
	{
		const bool bWaypoint = S.Kind == KspMapSite::Waypoint;
		const FString Sprite = bWaypoint ? TEXT("waypoints/") + S.Icon
			: S.Icon == TEXT("ksc") ? TEXT("OrbitIcons_KSC") : S.Icon == TEXT("runway") ? TEXT("OrbitIcons_Runway") : TEXT("OrbitIcons_LaunchSite");
		const FString Name = bWaypoint ? FString::Printf(TEXT("node_waypoint_%d"), S.Id) : FString::Printf(TEXT("node_site_%d"), S.Id);
		FKspMapNode& Node = Add(Name, ToScaled(S.Position), Sprite, S.Caption, S.Color, bWaypoint ? 26.0f : 28.0f);
		Node.TextColor = S.TextColor;
		Node.MenuKind = KspMapMenu::Node;
		Node.MenuId = S.Id;
	}
}

void SKspMapView::FillMenu(int32 Kind, int32 Id, double Ut, int32 TargetIndex)
{
	Menu.Reset();
	MenuHeader.Reset();
	FKspMapActions Actions;
	if (!OnMenu.IsBound() || !OnMenu.Execute(Kind, Id, Ut, Actions))
	{
		return;
	}
	for (const FKspMapAction& A : Actions.Entries)
	{
		// core does not know the shell's target list: the node says which entry of it is the clicked object's
		const bool bFocus = A.Command == KspCommand::MapSetTarget && A.I0 < 0;
		// the tracking station cannot be reached from a flight here
		const bool bEnabled = A.bEnabled && A.Command != KspMapCmd::TrackingStation && !(bFocus && TargetIndex == INDEX_NONE);
		Menu.Add({ A.Label, A.Command, bFocus ? TargetIndex : A.I0, A.D0, bEnabled });
	}
	if (!Menu.IsEmpty())
	{
		MenuHeader = KspPlainText(Actions.Header);
	}
}

void SKspMapView::OpenObjectMenu(const FKspMapNode& Node)
{
	Menu.Reset();
	MenuHeader.Reset();
	if (Node.MenuKind != INDEX_NONE)
	{
		FillMenu(Node.MenuKind, Node.MenuId, 0.0, Node.TargetIndex);
	}
}

void SKspMapView::BuildGizmo(const FVector2D& ViewSize)
{
	HandleList.Reset();
	if (Selected == INDEX_NONE)
	{
		return;
	}
	const FKspMapNode* Node = FindNode(FName(*FString::Printf(TEXT("node_maneuver_%d"), Selected)));
	const FKspPatch* Before = Frame.Data.Patches.FindByPredicate([](const FKspPatch& P) { return !P.bFlightPlan && P.bVisible; });
	FVector2D Centre;
	if (!Node || !Before || !Project(Node->Position, ViewSize, Centre))
	{
		return;
	}
	// the orbit's tangent at the node, then the node frame of ManeuverNode: LookRotation(prograde, r x v), x = radial
	double Best = TNumericLimits<double>::Max();
	FVector Tangent = FVector::ForwardVector, Radius = FVector::UpVector;
	for (int32 I = 0; I + 1 < Before->Points.Num(); ++I)
	{
		const double D = FVector::Dist(ToScaled(Before->Points[I]), Node->Position);
		if (D < Best && !Before->Points[I + 1].Equals(Before->Points[I]))
		{
			Best = D;
			Tangent = (Before->Points[I + 1] - Before->Points[I]).GetSafeNormal();
			Radius = Before->Points[I] - Before->RefBody;
		}
	}
	const FVector Normal = FVector::CrossProduct(Radius, Tangent).GetSafeNormal();
	const FVector Radial = FVector::CrossProduct(Normal, Tangent).GetSafeNormal();
	const double Step = 0.02 * FVector::Dist(Node->Position, Frame.CameraPosition);
	auto ScreenAxis = [&](const FVector& Direction, const FVector2D& Fallback)
	{
		FVector2D Tip;
		if (!Project(Node->Position + FKspAxis::DirectionToUe(Direction) * Step, ViewSize, Tip))
		{
			return Fallback;
		}
		// a direction along the line of sight has no screen direction of its own
		const FVector2D Delta = Tip - Centre;
		return Delta.Size() > 2.0 ? Delta.GetSafeNormal() : Fallback;
	};
	const struct { const TCHAR* Name; const TCHAR* Sprite; int32 Component; double Sign; FVector Direction; FVector2D Fallback; } Kinds[6] = {
		{ TEXT("prograde"), TEXT("ManNode_ProgradeButton_0"), 2, 1.0, Tangent, FVector2D(1.0, 0.0) },
		{ TEXT("retrograde"), TEXT("ManNode_RetrogradeButton_0"), 2, -1.0, -Tangent, FVector2D(-1.0, 0.0) },
		{ TEXT("normal"), TEXT("ManNode_Normal_Button_0"), 1, 1.0, Normal, FVector2D(0.0, -1.0) },
		{ TEXT("antinormal"), TEXT("ManNode_AntinormalButton_0"), 1, -1.0, -Normal, FVector2D(0.0, 1.0) },
		{ TEXT("radialout"), TEXT("ManNode_RadialOutButton_0"), 0, 1.0, Radial, FVector2D(0.7071, -0.7071) },
		{ TEXT("radialin"), TEXT("ManNode_RadialInButton_0"), 0, -1.0, -Radial, FVector2D(-0.7071, 0.7071) },
	};
	for (const auto& Kind : Kinds)
	{
		FKspMapHandle& Handle = HandleList.AddDefaulted_GetRef();
		Handle.Name = Kind.Name;
		Handle.Sprite = Kind.Sprite;
		Handle.Component = Kind.Component;
		Handle.Sign = Kind.Sign;
		Handle.Axis = ScreenAxis(Kind.Direction, Kind.Fallback);
		Handle.Position = Centre + Handle.Axis * HandlePixels;
	}
	FKspMapHandle& Delete = HandleList.AddDefaulted_GetRef();
	Delete.Name = "delete";
	Delete.Sprite = TEXT("ManeuverDeleteButton_0");
	Delete.Position = Centre + FVector2D(1.3 * HandlePixels, 1.3 * HandlePixels);
}

bool SKspMapView::PickOrbit(const FVector2D& At, const FVector2D& ViewSize, double& OutUt) const
{
	const FKspPatch* Patch = Frame.Data.Patches.FindByPredicate([](const FKspPatch& P) { return !P.bFlightPlan && P.bVisible; });
	// a closed final patch spans one period from StartUT, which is what makes the time derivable (the view has no time per point)
	if (!Patch || Patch->EndTransition != KspTransition::Final || Patch->Points.Num() < 3)
	{
		return false;
	}
	double Best = PickPixels;
	FVector Point = FVector::ZeroVector;
	for (int32 I = 0; I + 1 < Patch->Points.Num(); ++I)
	{
		const FVector A = ToScaled(Patch->Points[I]), B = ToScaled(Patch->Points[I + 1]);
		FVector2D Pa, Pb;
		double T = 0.0;
		if (Project(A, ViewSize, Pa) && Project(B, ViewSize, Pb))
		{
			const double D = SegmentDistance(At, Pa, Pb, T);
			const FVector P = FMath::Lerp(A, B, T);
			if (D < Best && !Occluded(P))
			{
				Best = D;
				Point = P;
			}
		}
	}
	if (Best >= PickPixels)
	{
		return false;
	}
	const FVector Centre = ToScaled(Patch->RefBody);
	const FVector Pe = ToScaled(Patch->Pe) - Centre;
	const double Rp = Pe.Size(), Ra = FVector::Dist(ToScaled(Patch->Ap), Centre);
	const double E = (Ra - Rp) / (Ra + Rp);
	const FVector Normal = FVector::CrossProduct(ToScaled(Patch->Points[0]) - Centre, ToScaled(Patch->Points[1]) - Centre).GetSafeNormal();
	if (!(E >= 0.0 && E < 1.0) || Normal.IsZero())
	{
		return false;
	}
	const FVector U = Pe.GetSafeNormal(), W = FVector::CrossProduct(Normal, U);
	auto Anomaly = [&](const FVector& P)
	{
		return MeanAnomaly(FMath::Atan2(FVector::DotProduct(P - Centre, W), FVector::DotProduct(P - Centre, U)), E);
	};
	double Fraction = (Anomaly(Point) - Anomaly(ToScaled(Patch->Start))) / (2.0 * UE_DOUBLE_PI);
	Fraction -= FMath::FloorToDouble(Fraction);
	OutUt = Patch->StartUt + Fraction * (Patch->EndUt - Patch->StartUt);
	return true;
}

bool SKspMapView::HasMouseFocus() const
{
	if (DragHandle || MenuEntryAt(Pointer) != INDEX_NONE)
	{
		return true;
	}
	return HandleList.ContainsByPredicate([this](const FKspMapHandle& H) { return FVector2D::Distance(H.Position, Pointer) < 16.0; });
}

bool SKspMapView::Press(const FVector2D& At, const FVector2D& ViewSize, bool bDoubleClick)
{
	LastViewSize = ViewSize;
	Pointer = At;
	for (const FKspMapHandle& Handle : HandleList)
	{
		if (FVector2D::Distance(Handle.Position, At) < 16.0)
		{
			if (Handle.Name == "delete")
			{
				OnCommand.ExecuteIfBound(KspCommand::ManeuverRemove, Selected, 0, 0.0);
				Selected = INDEX_NONE;
				HandleList.Reset();
			}
			else
			{
				DragHandle = Handle;
				GrabAt = At;
			}
			return true;
		}
	}
	if (!Menu.IsEmpty())
	{
		const int32 Row = MenuEntryAt(At);
		const FKspMapMenuEntry Entry = Row != INDEX_NONE ? Menu[Row] : FKspMapMenuEntry();
		if (Row != INDEX_NONE && !Entry.bEnabled)
		{
			return true;
		}
		Menu.Reset();
		MenuHeader.Reset();
		if (Row != INDEX_NONE)
		{
			OnCommand.ExecuteIfBound(Entry.Command, Entry.I0, 0, Entry.D0);
			return true;
		}
	}
	const int32 Top = NodeAt(At, ViewSize);
	if (Top != INDEX_NONE)
	{
		const FKspMapNode& Node = NodeList[Top];
		if (Node.Maneuver != INDEX_NONE)
		{
			Selected = Node.Maneuver;
			BuildGizmo(ViewSize);
			return true;
		}
		if (bDoubleClick && Node.TargetIndex != INDEX_NONE)
		{
			OnCommand.ExecuteIfBound(KspCommand::MapSetTarget, Node.TargetIndex, 0, 0.0);
			return true;
		}
		// the topmost node that offers something: what an icon without a menu covers (a stage just dropped shares the active
		// vessel's pixel) opens its own
		for (int32 I = Top; I >= 0; --I)
		{
			FVector2D Screen;
			if (Project(NodeList[I].Position, ViewSize, Screen) && FVector2D::Distance(Screen, At) <= 0.5 * NodeList[I].PixelSize)
			{
				OpenObjectMenu(NodeList[I]);
				if (!Menu.IsEmpty())
				{
					PlaceMenu(At, ViewSize);
					return true;
				}
			}
		}
	}
	Selected = INDEX_NONE;
	HandleList.Reset();
	// OrbitTargeter.cs:537-575: a click on the own orbit, also where an apsis icon of it lies
	if (PickOrbit(At, ViewSize, MenuUt))
	{
		FillMenu(KspMapMenu::Patch, 0, MenuUt, INDEX_NONE);
		PlaceMenu(At, ViewSize);
		if (!Menu.IsEmpty())
		{
			return true;
		}
	}
	return Top != INDEX_NONE;
}

// KSP's menu lies over everything; this view is under the HUD, so the menu is kept between the HUD's upper bars and the navball
void SKspMapView::PlaceMenu(const FVector2D& At, const FVector2D& ViewSize)
{
	const double Height = MenuRow * Menu.Num();
	MenuPosition.X = FMath::Clamp(At.X + 10.0, 0.0, FMath::Max(ViewSize.X - MenuWidth - 8.0, 0.0));
	MenuPosition.Y = FMath::Clamp(At.Y - 13.0, TopOfMenu, FMath::Max(ViewSize.Y - BottomOfMenu - Height, TopOfMenu));
}

int32 SKspMapView::NodeAt(const FVector2D& At, const FVector2D& ViewSize) const
{
	for (int32 I = NodeList.Num() - 1; I >= 0; --I)
	{
		FVector2D Screen;
		if (Project(NodeList[I].Position, ViewSize, Screen) && FVector2D::Distance(Screen, At) <= 0.5 * NodeList[I].PixelSize)
		{
			return I;
		}
	}
	return INDEX_NONE;
}

bool SKspMapView::Pin(const FVector2D& At, const FVector2D& ViewSize)
{
	const int32 Index = NodeAt(At, ViewSize);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FName PinTag = NodeList[Index].Tag;
	if (!Pinned.Remove(PinTag))
	{
		Pinned.Add(PinTag);
	}
	return true;
}

void SKspMapView::Move(const FVector2D& At, const FVector2D& ViewSize)
{
	LastViewSize = ViewSize;
	Pointer = At;
	Hovered = NAME_None;
	for (const FKspMapNode& Node : NodeList)
	{
		FVector2D Screen;
		if (Project(Node.Position, ViewSize, Screen) && FVector2D::Distance(Screen, At) <= 0.5 * Node.PixelSize)
		{
			Hovered = Node.Tag;
		}
	}
}

void SKspMapView::Release()
{
	DragHandle.Reset();
}

FReply SKspMapView::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	if (Event.GetEffectingButton() == EKeys::RightMouseButton && NodeAt(Local, Geometry.GetLocalSize()) != INDEX_NONE)
	{
		RightDown = Local;
		return FReply::Handled();
	}
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton ||
		!Press(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), Geometry.GetLocalSize(), false))
	{
		return FReply::Unhandled();
	}
	return DragHandle ? FReply::Handled().CaptureMouse(SharedThis(this)) : FReply::Handled();
}

FReply SKspMapView::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return Event.GetEffectingButton() == EKeys::LeftMouseButton &&
		Press(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), Geometry.GetLocalSize(), true)
		? FReply::Handled() : FReply::Unhandled();
}

FReply SKspMapView::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Move(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), Geometry.GetLocalSize());
	return FReply::Unhandled();
}

FReply SKspMapView::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (RightDown && Event.GetEffectingButton() == EKeys::RightMouseButton)
	{
		const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
		if (FVector2D::Distance(Local, *RightDown) < 4.0)
		{
			Pin(Local, Geometry.GetLocalSize());
		}
		RightDown.Reset();
		return FReply::Handled();
	}
	if (DragHandle && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		Release();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

int32 SKspMapView::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	LastViewSize = Size;
	for (const FKspMapLine& Line : LineList)
	{
		TArray<FVector2f> Run;
		auto Flush = [&]()
		{
			if (Run.Num() > 1)
			{
				FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Run, ESlateDrawEffect::None, Line.Color, true, 2.5f);
			}
			Run.Reset();
		};
		bool bPreviousVisible = false;
		FVector2D Previous;
		const TArray<FVector>& Drawn = Line.Curve.IsEmpty() ? Line.Points : Line.Curve;
		const int32 Steps = Line.Curve.IsEmpty() ? 1 : FKspMapLine::SplineSteps;
		for (int32 I = 0; I < Drawn.Num(); ++I)
		{
			FVector2D Screen;
			const bool bVisible = Project(Drawn[I], Size, Screen) && !Occluded(Drawn[I]);
			// dashes go by the sample the segment ends at, not by the spline's pieces
			const bool bGap = Line.bDashed && ((I + Steps - 1) / Steps % 2) == 0;
			if (bVisible && bPreviousVisible && !bGap)
			{
				if (Run.IsEmpty())
				{
					Run.Add(FVector2f(Previous));
				}
				Run.Add(FVector2f(Screen));
			}
			else
			{
				Flush();
			}
			bPreviousVisible = bVisible;
			Previous = Screen;
		}
		Flush();
	}

	auto Icon = [&](const FString& Name, const FVector2D& Centre, float Pixels, const FLinearColor& Color, int32 AtLayer)
	{
		const FKspHudSprite* Sprite = Assets ? Assets->Sprite(Name) : nullptr;
		const FVector2D Half(0.5f * Pixels, 0.5f * Pixels);
		if (Sprite)
		{
			KspDrawSprite(Out, AtLayer, Geometry, *Sprite, FVector2f(Centre - Half), FVector2f(Centre + Half), Color.ToFColor(true));
		}
		else
		{
			FSlateDrawElement::MakeBox(Out, AtLayer, Geometry.ToPaintGeometry(FVector2f(Half), FSlateLayoutTransform(FVector2f(Centre - Half * 0.5))),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
		}
	};
	auto Text = [&](const FString& Value, const FVector2D& At, const FLinearColor& Color, int32 AtLayer)
	{
		const FSlateFontInfo Font = Assets ? Assets->Font(11, true) : FCoreStyle::GetDefaultFontStyle("Bold", 11);
		FSlateDrawElement::MakeText(Out, AtLayer, Geometry.ToPaintGeometry(FVector2f(300.0f, 16.0f), FSlateLayoutTransform(FVector2f(At) + FVector2f(1.0f, 1.0f))),
			Value, Font, ESlateDrawEffect::None, FLinearColor::Black);
		FSlateDrawElement::MakeText(Out, AtLayer + 1, Geometry.ToPaintGeometry(FVector2f(300.0f, 16.0f), FSlateLayoutTransform(FVector2f(At))),
			Value, Font, ESlateDrawEffect::None, Color);
	};
	Captions.Reset();
	TArray<FBox2D> Taken;
	TArray<TPair<const FKspMapNode*, FVector2D>> Captioned;
	for (const FKspMapNode& Node : NodeList)
	{
		FVector2D Screen;
		if (!Project(Node.Position, Size, Screen))
		{
			continue;
		}
		Icon(Node.Sprite, Screen, Node.PixelSize, Node.Color, Layer + 1);
		Taken.Add(FBox2D(Screen - FVector2D(0.5 * Node.PixelSize), Screen + FVector2D(0.5 * Node.PixelSize)));
		if (Node.bCaptionShown)
		{
			Captioned.Emplace(&Node, Screen);
		}
	}
	// KSP pushes hovered and pinned captions apart (MapNode.MoveAwayFromEachOthers); here each takes the first free place around its
	// icon: right, left, below, above, and then further down
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateFontInfo CaptionFont = Assets ? Assets->Font(11, true) : FCoreStyle::GetDefaultFontStyle("Bold", 11);
	for (const TPair<const FKspMapNode*, FVector2D>& Entry : Captioned)
	{
		const FKspMapNode& Node = *Entry.Key;
		TArray<FString> Rows;
		Node.Caption.ParseIntoArrayLines(Rows);
		double Width = 0.0;
		for (FString& Row : Rows)
		{
			Row = KspPlainText(Row);
			Width = FMath::Max(Width, double(Measure->Measure(Row, CaptionFont).X));
		}
		const FVector2D Box(Width + 2.0, 14.0 * Rows.Num() + 2.0);
		const double Gap = 0.5 * Node.PixelSize + 2.0;
		const FVector2D& C = Entry.Value;
		const FVector2D Places[4] = { C + FVector2D(Gap, -8.0), C + FVector2D(-Gap - Box.X, -8.0), C + FVector2D(-0.5 * Box.X, Gap),
			C + FVector2D(-0.5 * Box.X, -Gap - Box.Y) };
		auto Free = [&Taken, &Box](const FVector2D& At)
		{
			const FBox2D Rect(At, At + Box);
			return !Taken.ContainsByPredicate([&Rect](const FBox2D& Other) { return Other.Intersect(Rect); });
		};
		FVector2D At = Places[0];
		int32 Try = 0;
		for (; Try < 4 && !Free(Places[Try]); ++Try) {}
		if (Try < 4)
		{
			At = Places[Try];
		}
		else
		{
			for (int32 Down = 1; Down <= 8 && !Free(At); ++Down)
			{
				At = Places[0] + FVector2D(0.0, Down * Box.Y);
			}
		}
		const FBox2D Rect(At, At + Box);
		Taken.Add(Rect);
		Captions.Add(Node.Tag, Rect);
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			Text(Rows[I], At + FVector2D(0.0, 14.0 * I), Node.TextColor, Layer + 2);
		}
	}
	for (const FKspMapHandle& Handle : HandleList)
	{
		Icon(Handle.Sprite, Handle.Position, 26.0f, FLinearColor::White, Layer + 4);
	}
	if (Selected != INDEX_NONE && Frame.Data.Maneuvers.IsValidIndex(Selected) && !HandleList.IsEmpty())
	{
		const FKspManeuver& M = Frame.Data.Maneuvers[Selected];
		const FVector2D At = HandleList.Last().Position + FVector2D(-40.0, 20.0);
		Text(FString::Printf(TEXT("dV %.1f m/s"), M.BurnDv), At, FLinearColor::White, Layer + 5);
		Text(FString::Printf(TEXT("T %+.0f s"), -M.TimeTo), At + FVector2D(0.0, 15.0), FLinearColor::White, Layer + 5);
	}
	auto Row = [&](const FVector2D& At, const FString& Label, const FLinearColor& Back, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(Out, Layer + 6, Geometry.ToPaintGeometry(FVector2f(MenuWidth, MenuRow), FSlateLayoutTransform(FVector2f(At))),
			FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Back);
		Text(Label, At + FVector2D(12.0, 5.0), Color, Layer + 7);
	};
	if (!Menu.IsEmpty() && !MenuHeader.IsEmpty())
	{
		Row(MenuPosition - FVector2D(0.0, MenuRow), MenuHeader, FLinearColor(0.09f, 0.11f, 0.13f, 0.95f), FLinearColor(0.55f, 0.85f, 0.45f));
	}
	for (int32 I = 0; I < Menu.Num(); ++I)
	{
		Row(MenuPosition + FVector2D(0.0, MenuRow * I), Menu[I].Label, FLinearColor(0.02f, 0.02f, 0.02f, 0.9f),
			Menu[I].bEnabled ? FLinearColor::White : FLinearColor(0.35f, 0.35f, 0.35f));
	}
	return Layer + 9;
}
