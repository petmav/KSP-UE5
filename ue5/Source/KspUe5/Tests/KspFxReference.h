#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "KspFxRender.h"
#include "TextureResource.h"

/**
 * The picture the game would show, computed on the CPU (WP-UE-16e): the formulas of the game's particle shaders and Unity's blend
 * functions on 8 bit display values, one fragment after the other. It shares no code with KspFxRender / KspFx.usf: quads are met by view
 * rays, the depth is a distance along the view axis, the sea is a sphere in doubles.
 */
struct FKspFxReference
{
	enum class EMode : uint8
	{
		/** The game: every blend on display values, the 8 bit target rounds and clamps after each. */
		Game,
		/** Unreal's translucency (the shell before WP-UE-16e): every blend on linear light, white = Gain, the engine's tone curve at the end. */
		LinearLight,
		/** The same with an emissive linearised around the scene behind the particle, so that one thin layer adds the game's display value. */
		PerParticle,
		/** Display values gathered off screen as added colour and remaining share, composited over the scene once. */
		Gathered,
	};

	/** The colour (rgb) and alpha of a fragment as the game's shader hands it to the blend unit. Vertex: Color32; texel: stored values. */
	static FVector4f Fragment(EKspFxBlend Blend, const FVector4f& Vertex, const FLinearColor& Tint, const FVector4f& Texel)
	{
		auto Clamp = [](float V) { return FMath::Clamp(V, 0.0f, 1.0f); };
		if (Blend == EKspFxBlend::AdditiveSoft)
		{
			const float A = Vertex.W * Texel.W;
			return FVector4f(Clamp(Vertex.X * Texel.X * A * Tint.R), Clamp(Vertex.Y * Texel.Y * A * Tint.G), Clamp(Vertex.Z * Texel.Z * A * Tint.B), 1.0f);
		}
		if (Blend == EKspFxBlend::Premultiplied)
		{
			// Particle Premultiply Blend.shader: return i.color * tex2D(_MainTex, i.texcoord) * i.color.a
			return FVector4f(Vertex.X * Texel.X, Vertex.Y * Texel.Y, Vertex.Z * Texel.Z, Vertex.W * Texel.W) * Vertex.W;
		}
		return FVector4f(Clamp(2.0f * Vertex.X * Tint.R * Texel.X), Clamp(2.0f * Vertex.Y * Tint.G * Texel.Y), Clamp(2.0f * Vertex.Z * Tint.B * Texel.Z),
			Clamp(2.0f * Vertex.W * Tint.A * Texel.W));
	}

	/** One channel of Blend SrcAlpha One / SrcAlpha OneMinusSrcAlpha / One OneMinusSrcAlpha / One OneMinusSrcColor. */
	static float Over(EKspFxBlend Blend, float Under, float C, float A)
	{
		return Blend == EKspFxBlend::Additive ? Under + C * A : Blend == EKspFxBlend::Alpha ? C * A + Under * (1.0f - A)
			: Blend == EKspFxBlend::Premultiplied ? C + Under * (1.0f - A) : C + Under * (1.0f - C);
	}

	/** The radiance of a white surface under the shell's sun: 10 lux / pi. */
	static constexpr float Gain = 10.0f / UE_PI;
	static constexpr float Gamma = 2.2f;

	/** The engine's default tone curve for a grey (PostProcessCombineLUTs.usf / TonemapCommon.ush FilmToneMap: slope 0.88, toe 0.55, shoulder 0.26, white clip 0.04), then sRGB. */
	static float ToDisplay(float Light)
	{
		constexpr float Slope = 0.88f, Toe = 0.55f, Shoulder = 0.26f, WhiteClip = 0.04f, Grey = 0.18f;
		constexpr float ToeScale = 1.0f - Toe, ShoulderScale = 1.0f + WhiteClip - Shoulder;
		const float Bt = Grey / ToeScale - 1.0f;
		const float ToeMatch = FMath::LogX(10.0f, Grey) - 0.5f * FMath::Loge((1.0f + Bt) / (1.0f - Bt)) * (ToeScale / Slope);
		const float Straight = (1.0f - Toe) / Slope - ToeMatch, ShoulderMatch = Shoulder / Slope - Straight;
		const float X = FMath::LogX(10.0f, FMath::Max(Light, 1e-6f));
		const float Line = Slope * (X + Straight);
		const float Low = X < ToeMatch ? 2.0f * ToeScale / (1.0f + FMath::Exp(-2.0f * Slope / ToeScale * (X - ToeMatch))) : Line;
		const float High = X > ShoulderMatch ? 1.0f + WhiteClip - 2.0f * ShoulderScale / (1.0f + FMath::Exp(2.0f * Slope / ShoulderScale * (X - ShoulderMatch))) : Line;
		float T = FMath::Clamp((X - ToeMatch) / (ShoulderMatch - ToeMatch), 0.0f, 1.0f);
		T = ShoulderMatch < ToeMatch ? 1.0f - T : T;
		const float Film = FMath::Clamp(FMath::Lerp(Low, High, (3.0f - 2.0f * T) * T * T), 0.0f, 1.0f);
		return Film <= 0.0031308f ? 12.92f * Film : 1.055f * FMath::Pow(Film, 1.0f / 2.4f) - 0.055f;
	}

	/** The light that ToDisplay shows as this value. */
	static float ToLight(float Display)
	{
		float Low = 1e-6f, High = 64.0f;
		for (int32 I = 0; I < 40; ++I)
		{
			const float Middle = FMath::Sqrt(Low * High);
			(ToDisplay(Middle) < Display ? Low : High) = Middle;
		}
		return Low;
	}

	static float To8Bit(float V) { return FMath::RoundToFloat(FMath::Clamp(V, 0.0f, 1.0f) * 255.0f) / 255.0f; }

	/** One pixel's value while the particles are blended, in the units of its mode. */
	struct FPixel
	{
		FVector3f Value = FVector3f::ZeroVector;
		/** PerParticle: the scene's display value; Gathered: the scene's remaining share. */
		FVector3f Extra = FVector3f::OneVector;
		/** PerParticle: d light / d display at the scene's value. */
		FVector3f Slope = FVector3f::ZeroVector;
	};

	static FPixel Begin(EMode Mode, const FVector3f& Scene)
	{
		FPixel P;
		if (Mode == EMode::LinearLight || Mode == EMode::PerParticle)
		{
			for (int32 I = 0; I < 3; ++I)
			{
				P.Value[I] = ToLight(Scene[I]);
				P.Slope[I] = Mode == EMode::PerParticle ? (ToLight(FMath::Min(1.0f, Scene[I] + 0.005f)) - ToLight(Scene[I] - 0.005f)) / 0.01f : 0.0f;
			}
			P.Extra = Scene;
		}
		else if (Mode == EMode::Game)
		{
			P.Value = Scene;
		}
		return P;
	}

	static void Blend(EMode Mode, EKspFxBlend Kind, const FVector4f& F, FPixel& P)
	{
		const float Largest = FMath::Max3(F.X, F.Y, F.Z);
		for (int32 I = 0; I < 3; ++I)
		{
			const float C = F[I];
			float& V = P.Value[I];
			switch (Mode)
			{
			case EMode::Game:
				V = To8Bit(Over(Kind, V, C, F.W));
				break;
			case EMode::LinearLight:
				// soft: a premultiplied composite with the largest channel, as the shell did before WP-UE-16e
				V = Kind == EKspFxBlend::AdditiveSoft ? Gain * FMath::Pow(C, Gamma) + V * (1.0f - Largest) : Over(Kind, V, Gain * FMath::Pow(C, Gamma), F.W);
				break;
			case EMode::PerParticle:
				if (Kind == EKspFxBlend::Alpha)
				{
					V = Over(Kind, V, ToLight(C), F.W);
				}
				else
				{
					V += P.Slope[I] * (Kind == EKspFxBlend::Additive ? C * F.W : C - (Kind == EKspFxBlend::Premultiplied ? F.W : C) * P.Extra[I]);
				}
				break;
			case EMode::Gathered:
			{
				const float Rest = Kind == EKspFxBlend::Additive ? 1.0f : Kind == EKspFxBlend::Alpha || Kind == EKspFxBlend::Premultiplied ? 1.0f - F.W : 1.0f - C;
				V = Over(Kind, V, C, F.W);
				P.Extra[I] *= Rest;
				break;
			}
			}
		}
	}

	/** The display value at the end. */
	static FVector3f End(EMode Mode, const FVector3f& Scene, const FPixel& P)
	{
		FVector3f Out;
		for (int32 I = 0; I < 3; ++I)
		{
			const float V = Mode == EMode::Game ? P.Value[I] : Mode == EMode::Gathered ? P.Value[I] + Scene[I] * P.Extra[I] : ToDisplay(P.Value[I]);
			Out[I] = FMath::Clamp(V, 0.0f, 1.0f);
		}
		return Out;
	}

	// ---- a whole draw list seen by a camera

	/** The levels of a texture as stored values, and a bilinear look-up between two of them. */
	struct FLevels
	{
		struct FLevel
		{
			int32 Width = 0, Height = 0;
			TArray<FColor> Texels;
		};
		TArray<FLevel> Levels;

		static void DecodeBlock(const uint8* Block, bool bAlpha, FColor (&Out)[16])
		{
			uint8 Alpha[16];
			FMemory::Memset(Alpha, 255, 16);
			if (bAlpha)
			{
				const int32 A0 = Block[0], A1 = Block[1];
				uint64 Bits = 0;
				for (int32 I = 0; I < 6; ++I)
				{
					Bits |= uint64(Block[2 + I]) << (8 * I);
				}
				for (int32 I = 0; I < 16; ++I)
				{
					const int32 K = int32((Bits >> (3 * I)) & 7);
					Alpha[I] = uint8(K == 0 ? A0 : K == 1 ? A1 : A0 > A1 ? ((8 - K) * A0 + (K - 1) * A1) / 7 : K == 6 ? 0 : K == 7 ? 255 : ((6 - K) * A0 + (K - 1) * A1) / 5);
				}
				Block += 8;
			}
			const uint32 C0 = Block[0] | (Block[1] << 8), C1 = Block[2] | (Block[3] << 8);
			auto Wide = [](uint32 C) { const int32 R = (C >> 11) & 31, G = (C >> 5) & 63, B = C & 31; return FIntVector((R << 3) | (R >> 2), (G << 2) | (G >> 4), (B << 3) | (B >> 2)); };
			const FIntVector E0 = Wide(C0), E1 = Wide(C1);
			const uint32 Bits = Block[4] | (Block[5] << 8) | (Block[6] << 16) | (uint32(Block[7]) << 24);
			for (int32 I = 0; I < 16; ++I)
			{
				const int32 K = (Bits >> (2 * I)) & 3;
				const bool bFour = bAlpha || C0 > C1;
				const FIntVector E = K == 0 ? E0 : K == 1 ? E1 : bFour ? (K == 2 ? (E0 * 2 + E1) / 3 : (E0 + E1 * 2) / 3) : K == 2 ? (E0 + E1) / 2 : FIntVector::ZeroValue;
				Out[I] = FColor(uint8(E.X), uint8(E.Y), uint8(E.Z), (!bFour && K == 3) ? 0 : Alpha[I]);
			}
		}

		bool Read(UTexture2D* Texture)
		{
			const FTexturePlatformData* Data = Texture ? Texture->GetPlatformData() : nullptr;
			if (!Data || (Data->PixelFormat != PF_DXT1 && Data->PixelFormat != PF_DXT5 && Data->PixelFormat != PF_B8G8R8A8))
			{
				return false;
			}
			for (const FTexture2DMipMap& Mip : Data->Mips)
			{
				FLevel& L = Levels.AddDefaulted_GetRef();
				L.Width = Mip.SizeX;
				L.Height = Mip.SizeY;
				L.Texels.SetNumZeroed(L.Width * L.Height);
				const int64 Size = Mip.BulkData.GetBulkDataSize();
				const uint8* Bytes = static_cast<const uint8*>(Mip.BulkData.LockReadOnly());
				const bool bDxt5 = Data->PixelFormat == PF_DXT5;
				if (Bytes && Data->PixelFormat == PF_B8G8R8A8 && Size >= int64(L.Texels.Num()) * 4)
				{
					FMemory::Memcpy(L.Texels.GetData(), Bytes, L.Texels.Num() * 4);
				}
				else if (Bytes && Data->PixelFormat != PF_B8G8R8A8)
				{
					const int32 Across = (L.Width + 3) / 4, Down = (L.Height + 3) / 4;
					for (int32 B = 0; B < Across * Down && int64(B + 1) * (bDxt5 ? 16 : 8) <= Size; ++B)
					{
						FColor Block[16];
						DecodeBlock(Bytes + B * (bDxt5 ? 16 : 8), bDxt5, Block);
						for (int32 I = 0; I < 16; ++I)
						{
							const int32 X = 4 * (B % Across) + I % 4, Y = 4 * (B / Across) + I / 4;
							if (X < L.Width && Y < L.Height)
							{
								L.Texels[Y * L.Width + X] = Block[I];
							}
						}
					}
				}
				Mip.BulkData.Unlock();
				if (!Bytes)
				{
					return false;
				}
			}
			return Levels.Num() > 0;
		}

		FVector4f Bilinear(int32 Level, const FVector2f& Uv) const
		{
			const FLevel& L = Levels[Level];
			const float X = Uv.X * L.Width - 0.5f, Y = Uv.Y * L.Height - 0.5f;
			const int32 X0 = FMath::FloorToInt32(X), Y0 = FMath::FloorToInt32(Y);
			auto At = [&L](int32 Px, int32 Py)
			{
				const FColor C = L.Texels[((Py % L.Height + L.Height) % L.Height) * L.Width + (Px % L.Width + L.Width) % L.Width];
				return FVector4f(C.R, C.G, C.B, C.A) / 255.0f;
			};
			return FMath::Lerp(FMath::Lerp(At(X0, Y0), At(X0 + 1, Y0), X - X0), FMath::Lerp(At(X0, Y0 + 1), At(X0 + 1, Y0 + 1), X - X0), Y - Y0);
		}

		FVector4f Sample(const FVector2f& Uv, float Lod) const
		{
			const float L = FMath::Clamp(Lod, 0.0f, float(Levels.Num() - 1));
			const int32 L0 = int32(L), L1 = FMath::Min(L0 + 1, Levels.Num() - 1);
			return FMath::Lerp(Bilinear(L0, Uv), Bilinear(L1, Uv), L - L0);
		}
	};

	struct FCamera
	{
		FVector Location;
		FQuat Rotation;
		double VerticalFov;
		int32 Width, Height;
	};

	struct FResult
	{
		/** Display values; the scene's own where no particle is. */
		TArray<FVector3f> Pixels;
		/** Fragments drawn on each pixel. */
		TArray<int32> Layers;
		int64 Fragments = 0;
		int32 Unread = 0;
	};

	/** The deviation of FKspFxSmokeLook on one layer. */
	static FVector4f Look(const FVector4f& Layer, const FKspFxSmokeLook& Smoke)
	{
		return FVector4f(1.0f - FMath::Pow(1.0f - Layer.X, Smoke.Lift), 1.0f - FMath::Pow(1.0f - Layer.Y, Smoke.Lift), 1.0f - FMath::Pow(1.0f - Layer.Z, Smoke.Lift),
			1.0f - FMath::Pow(1.0f - Layer.W, Smoke.Density));
	}

	/** Scene: the picture without particles (display values). Depth: cm along the view axis. */
	static FResult Render(EMode Mode, const FKspFxDrawList& List, const FCamera& Camera, const TArray<FVector3f>& Scene, const TArray<float>& Depth,
		const FKspFxSmokeLook& Smoke = FKspFxSmokeLook())
	{
		FResult Out;
		const int32 W = Camera.Width, H = Camera.Height;
		TArray<FPixel> Work;
		Work.SetNum(W * H);
		Out.Layers.SetNumZeroed(W * H);
		for (int32 I = 0; I < W * H; ++I)
		{
			Work[I] = Begin(Mode, Scene[I]);
		}
		const FVector F = Camera.Rotation.GetForwardVector(), R = Camera.Rotation.GetRightVector(), U = Camera.Rotation.GetUpVector();
		const double TanV = FMath::Tan(FMath::DegreesToRadians(Camera.VerticalFov) * 0.5), TanH = TanV * W / H;
		const FVector Sea = List.OceanCentre - Camera.Location;
		TMap<UTexture2D*, FLevels> Textures;
		for (const FKspFxBatch& Batch : List.Batches)
		{
			FLevels* Levels = Textures.Find(Batch.Source.Get());
			if (!Levels)
			{
				Levels = &Textures.Add(Batch.Source.Get());
				Out.Unread += Levels->Read(Batch.Source.Get()) ? 0 : 1;
			}
			if (Levels->Levels.IsEmpty())
			{
				continue;
			}
			for (int32 Q = Batch.First; Q < Batch.First + Batch.Num; ++Q)
			{
				const FKspFxQuad& Quad = List.Quads[Q];
				const FVector C = Batch.Base + FVector(Quad.Centre) - Camera.Location, X(Quad.Right), Y(Quad.Top);
				const FVector N = FVector::CrossProduct(X, Y);
				if (N.IsNearlyZero(1e-12))
				{
					continue;
				}
				FVector2D Low(W, H), High(0, 0);
				FVector2D Corners[4];
				bool bFront = true;
				for (int32 K = 0; K < 4; ++K)
				{
					const FVector P = C + X * (K == 1 || K == 2 ? 1.0 : -1.0) + Y * (K >= 2 ? 1.0 : -1.0);
					const double Z = P | F;
					bFront = bFront && Z > 1.0;
					Corners[K] = FVector2D((1.0 + (P | R) / (Z * TanH)) * 0.5 * W, (1.0 - (P | U) / (Z * TanV)) * 0.5 * H);
					Low = FVector2D::Min(Low, Corners[K]);
					High = FVector2D::Max(High, Corners[K]);
				}
				if (!bFront)
				{
					Low = FVector2D(0, 0);
					High = FVector2D(W, H);
				}
				// texels per pixel, from the quad's edges on the screen
				const FVector2D S = Corners[1] - Corners[0], T = Corners[3] - Corners[0];
				const double Area = S.X * T.Y - S.Y * T.X;
				const FVector2D Texels(Quad.UvSize.X * Levels->Levels[0].Width, Quad.UvSize.Y * Levels->Levels[0].Height);
				const double PerX = FVector2D(T.Y * Texels.X, -S.Y * Texels.Y).Size() / FMath::Max(1e-9, FMath::Abs(Area));
				const double PerY = FVector2D(-T.X * Texels.X, S.X * Texels.Y).Size() / FMath::Max(1e-9, FMath::Abs(Area));
				const float Lod = float(FMath::Log2(FMath::Max(1e-6, FMath::Max(PerX, PerY))));
				const FVector4f Vertex = FVector4f(Quad.Color.R, Quad.Color.G, Quad.Color.B, Quad.Color.A) / 255.0f;
				const double Across = X.SizeSquared(), Up = Y.SizeSquared(), Plane = C | N;
				for (int32 Py = FMath::Clamp(FMath::FloorToInt32(Low.Y), 0, H); Py < FMath::Clamp(FMath::CeilToInt32(High.Y), 0, H); ++Py)
				{
					for (int32 Px = FMath::Clamp(FMath::FloorToInt32(Low.X), 0, W); Px < FMath::Clamp(FMath::CeilToInt32(High.X), 0, W); ++Px)
					{
						const FVector Ray = F + R * ((2.0 * (Px + 0.5) / W - 1.0) * TanH) + U * ((1.0 - 2.0 * (Py + 0.5) / H) * TanV);
						const double Z = Plane / (Ray | N);   // the ray's length along the view axis
						if (Z < 10.0)
						{
							continue;
						}
						double Gap = Depth[Py * W + Px] - Z;   // to what is solid behind the layer
						const FVector P = Ray * Z - C;
						const double A = (P | X) / Across, B = (P | Y) / Up;   // the edges are at right angles
						if (FMath::Abs(A) >= 1.0 || FMath::Abs(B) >= 1.0 || Z > Depth[Py * W + Px])
						{
							continue;
						}
						if (List.OceanRadius > 0.0 && Sea.SizeSquared() > FMath::Square(List.OceanRadius))
						{
							const FVector D = Ray.GetSafeNormal();
							const double Along = D | Sea, Beside = Sea.SizeSquared() - Along * Along;
							const double Half = FMath::Square(List.OceanRadius) - Beside;
							if (Along > 0.0 && Half > 0.0)
							{
								const double Behind = Along - FMath::Sqrt(Half) - (Ray * Z).Size();
								if (Behind < 0.0)
								{
									continue;
								}
								Gap = FMath::Min(Gap, Behind);
							}
						}
						const FVector2f Uv = Quad.Uv + FVector2f(float(0.5 + 0.5 * A), float(0.5 + 0.5 * B)) * Quad.UvSize;
						FVector4f Layer = Fragment(Batch.Blend, Vertex, Batch.Tint, Levels->Sample(Uv, Lod));
						if (Batch.Blend == EKspFxBlend::Alpha)
						{
							Layer.W *= Batch.InvFade > 0.0f ? float(FMath::Clamp(Gap * Batch.InvFade, 0.0, 1.0)) : 1.0f;
							Layer = Look(Layer, Smoke);
						}
						Blend(Mode, Batch.Blend, Layer, Work[Py * W + Px]);
						++Out.Layers[Py * W + Px];
						++Out.Fragments;
					}
				}
			}
		}
		Out.Pixels.SetNumUninitialized(W * H);
		for (int32 I = 0; I < W * H; ++I)
		{
			Out.Pixels[I] = Out.Layers[I] > 0 ? End(Mode, Scene[I], Work[I]) : Scene[I];
		}
		return Out;
	}
};
