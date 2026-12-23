// TEMPORARY (measurement only, not committed): the billboards drawn as translucent meshes with the masters of WP-UE-16b/d.
#include "KspEffectsView.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

void KspDrawOld(AActor* Actor, UObject* Outer, const FKspFxDrawList* List)
{
	static TArray<TWeakObjectPtr<UProceduralMeshComponent>> Pool[3];
	int32 Used[3] = { 0, 0, 0 };
	if (List)
	{
		for (const FKspFxBatch& B : List->Batches)
		{
			const int32 K = int32(B.Blend);
			TArray<TWeakObjectPtr<UProceduralMeshComponent>>& P = Pool[K];
			const int32 I = Used[K]++;
			if (I >= P.Num()) { P.AddDefaulted(); }
			UProceduralMeshComponent* Mesh = P[I].Get();
			if (!Mesh || Mesh->GetOwner() != Actor)
			{
				const TCHAR* Master = K == 2 ? TEXT("M_KspParticleAdditiveSoft") : K == 0 ? TEXT("M_KspParticleAdditive") : TEXT("M_KspParticleAlpha");
				UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Master, Master));
				Mesh = NewObject<UProceduralMeshComponent>(Actor);
				Mesh->SetMobility(EComponentMobility::Movable);
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Mesh->SetCastShadow(false);
				Mesh->SetupAttachment(Actor->GetRootComponent());
				Mesh->RegisterComponent();
				Mesh->SetMaterial(0, UMaterialInstanceDynamic::Create(Parent, Mesh));
				P[I] = Mesh;
			}
			UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
			M->SetTextureParameterValue(TEXT("MainTex"), B.Source.Get());
			M->SetVectorParameterValue(TEXT("Tint"), B.Tint);
			M->SetScalarParameterValue(TEXT("Gain"), 10.0f / UE_PI);
			const int32 Capacity = FMath::DivideAndRoundUp(B.Num, 64) * 64;
			TArray<FVector> V; TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<int32> T;
			V.SetNumZeroed(Capacity * 4); UV.SetNumZeroed(Capacity * 4); C.SetNumZeroed(Capacity * 4);
			for (int32 Q = 0; Q < Capacity; ++Q)
			{
				if (Q < B.Num)
				{
					const FKspFxQuad& S = List->Quads[B.First + Q];
					const FVector Z(S.Centre), R(S.Right), U(S.Top);
					V[4 * Q] = Z - R - U; V[4 * Q + 1] = Z + R - U; V[4 * Q + 2] = Z + R + U; V[4 * Q + 3] = Z - R + U;
					const FVector2D A(S.Uv), W(S.UvSize);
					UV[4 * Q] = A; UV[4 * Q + 1] = A + FVector2D(W.X, 0); UV[4 * Q + 2] = A + W; UV[4 * Q + 3] = A + FVector2D(0, W.Y);
					for (int32 J = 0; J < 4; ++J) { C[4 * Q + J] = S.Color.ReinterpretAsLinear(); }
				}
				else
				{
					V[4 * Q + 1] = FVector(0.0, 0.01, 0.0); V[4 * Q + 2] = FVector(0.0, 0.01, 0.01); V[4 * Q + 3] = FVector(0.0, 0.0, 0.01);
				}
				const int32 N = 4 * Q;
				T.Append({ N, N + 1, N + 2, N, N + 2, N + 3 });
			}
			Mesh->SetWorldLocation(B.Base);
			FProcMeshSection* Section = Mesh->GetProcMeshSection(0);
			if (!Section || Section->ProcVertexBuffer.Num() != Capacity * 4)
			{
				Mesh->CreateMeshSection_LinearColor(0, V, T, TArray<FVector>(), UV, C, TArray<FProcMeshTangent>(), false, false);
			}
			else
			{
				Mesh->UpdateMeshSection_LinearColor(0, V, TArray<FVector>(), UV, C, TArray<FProcMeshTangent>(), false);
			}
			Mesh->SetVisibility(true);
		}
	}
	for (int32 K = 0; K < 3; ++K)
	{
		for (int32 I = Used[K]; I < Pool[K].Num(); ++I)
		{
			if (UProceduralMeshComponent* Mesh = Pool[K][I].Get()) { Mesh->SetVisibility(false); }
		}
	}
}
