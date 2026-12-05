#include "Simulation/ABBattleSubsystem.h"
#include "Simulation/ABTerrain.h"
#include "Data/ABBehaviorTuning.h"
#include "Data/ABTerrainSettings.h"

// =====================================================================
// Cartes d'influence en couches : les tables (données) puis le moteur (écrit une fois).
// =====================================================================

namespace
{
	constexpr float MapCellSize = 800.f;	// doit rester égal à UABBattleSubsystem::MapCell
	constexpr EABLayer NoGate = EABLayer::Count;
}

namespace ABInfluence
{
	// 1. Les couches.
	static const FABLayerDef Layers[] =
	{
		{ EABLayer::ArrowDanger,   true,  8.f,  1.f },
		{ EABLayer::Casualty,      true,  20.f, 1.f },
		{ EABLayer::Fear,          true,  10.f, 1.f },
		{ EABLayer::ChargeDanger,  true,  3.f,  1.f },
		{ EABLayer::Cover,         false, 0.f,  1.f },
		{ EABLayer::ShieldBearers, true,  0.f,  1.f },
		{ EABLayer::Blocked,       false, 0.f,  1.f },
		{ EABLayer::Choke,         false, 0.f,  1.f },
		{ EABLayer::HighGround,    false, 0.f,  1.f },
		{ EABLayer::Hollow,        false, 0.f,  1.f },
		{ EABLayer::Objective,     true,  0.f,  1.f },
		{ EABLayer::HoldZone,      true,  0.f,  1.f },
		{ EABLayer::AvoidZone,     true,  0.f,  1.f },
		{ EABLayer::Control,       true,  0.f,  1.f },	// recalculée depuis la chaleur (UpdateControlLayers)
		{ EABLayer::Vulnerability, false, 0.f,  1.f },	// idem
	};

	// 2. Les règles de pose : événement -> couche. (Quantité au centre, rayon en cases de 8 m.)
	static const FABStampRule Stamps[] =
	{
		{ EABInfluenceEvent::ArrowImpact, EABLayer::ArrowDanger,  true,  0.05f, 1 },	// une flèche tombée : très léger danger autour
		{ EABInfluenceEvent::SoldierFell, EABLayer::Casualty,     false, 0.10f, 1 },	// un homme tombé : ses camarades évitent l'endroit
		{ EABInfluenceEvent::SoldierFled, EABLayer::Fear,         false, 0.15f, 2 },	// un fuyard : la peur se propage
		{ EABInfluenceEvent::ChargeStep,  EABLayer::ChargeDanger, true,  0.03f, 1 },	// un cavalier lancé : une zone de danger qui avance
	};

	// 3. La table type x couche. Positif = attire, négatif = repousse.
	//                   couche                       Pied   Tireur  Cavalier  déclencheur                 sat.   près de la cible
	static const FABLayerWeight Weights[] =
	{
		{ EABLayer::ArrowDanger,   -0.5f, -0.8f, -0.6f, NoGate,                0.f,   1.f },
		{ EABLayer::Casualty,      -0.3f, -0.4f, -0.2f, NoGate,                0.f,   1.f },
		{ EABLayer::Fear,          -0.4f, -0.5f, -0.2f, NoGate,                0.f,   1.f },
		{ EABLayer::ChargeDanger,  -0.2f, -0.6f,  0.0f, NoGate,                0.f,   1.f },
		{ EABLayer::Cover,          0.6f,  0.3f,  0.0f, EABLayer::ArrowDanger, 0.3f,  1.f },	// le couvert attire quand des flèches tombent chez lui
		{ EABLayer::ShieldBearers,  0.6f,  0.5f,  0.0f, EABLayer::ArrowDanger, 0.3f,  1.f },	// les boucliers alliés aussi
		{ EABLayer::Blocked,        0.0f, -0.3f, -1.5f, NoGate,                0.f,   0.2f },	// la cavalerie garde sa mobilité, sauf près de sa proie
		{ EABLayer::Choke,          0.3f,  0.0f,  0.0f, NoGate,                0.f,   1.f },	// la mêlée cherche les goulots...
		{ EABLayer::HighGround,     0.3f,  0.4f,  0.0f, NoGate,                0.f,   1.f },	// ...et les positions défensives ; les tireurs cherchent les hauteurs
		{ EABLayer::Hollow,         0.0f, -0.4f,  0.0f, NoGate,                0.f,   1.f },	// et n'aiment pas les creux
		{ EABLayer::Objective,      0.5f,  0.5f,  0.5f, NoGate,                0.f,   1.f },	// zones peintes par le joueur
		{ EABLayer::HoldZone,       0.8f,  0.8f,  0.4f, NoGate,                0.f,   1.f },
		{ EABLayer::AvoidZone,     -1.0f, -1.0f, -1.0f, NoGate,                0.f,   1.f },
		{ EABLayer::Control,        0.0f,  0.3f,  0.0f, NoGate,                0.f,   1.f },	// les tireurs restent du côté qu'on contrôle
		{ EABLayer::Vulnerability,  0.0f,  0.0f,  0.6f, NoGate,                0.f,   1.f },	// la cavalerie cherche les brèches
	};
}

// ---------------------------------------------------------------------
// Moteur
// ---------------------------------------------------------------------

static int32 LayerIndex(EABLayer L, int32 Team, bool bPerTeam)
{
	return static_cast<int32>(L) * 2 + (bPerTeam ? (Team & 1) : 0);
}

void UABBattleSubsystem::InitInfluence()
{
	ControlStepCounter = 0;
	LayerDefs.Reset();
	StampRules.Reset();
	LayerWeights.Reset();
	for (const FABLayerDef& D : ABInfluence::Layers) { LayerDefs.Add(D); }
	for (const FABStampRule& R : ABInfluence::Stamps) { StampRules.Add(R); }
	for (const FABLayerWeight& W : ABInfluence::Weights) { LayerWeights.Add(W); }
	for (int32 C = 0; C < 3; ++C)
	{
		ClassRows[C].Reset();
	}
	for (int32 I = 0; I < LayerWeights.Num(); ++I)
	{
		const FABLayerWeight& W = LayerWeights[I];
		if (W.Foot != 0.f) { ClassRows[0].Add(I); }
		if (W.Ranged != 0.f) { ClassRows[1].Add(I); }
		if (W.Rider != 0.f) { ClassRows[2].Add(I); }
	}

	// Le rectangle de la bataille : celui des soldats au départ, élargi de 200 m. Hors du rectangle, rien ne compte.
	MapW = 0;
	MapH = 0;
	for (TArray<float>& M : LayerMaps)
	{
		M.Reset();
	}
	if (Soldiers.Num() == 0)
	{
		return;
	}
	FVector2D Min = Soldiers[0].Position;
	FVector2D Max = Soldiers[0].Position;
	for (const FABSoldier& S : Soldiers)
	{
		Min.X = FMath::Min(Min.X, S.Position.X);
		Min.Y = FMath::Min(Min.Y, S.Position.Y);
		Max.X = FMath::Max(Max.X, S.Position.X);
		Max.Y = FMath::Max(Max.Y, S.Position.Y);
	}
	MapOrigin = Min - FVector2D(20000.f, 20000.f);
	MapW = FMath::Clamp(FMath::CeilToInt32((Max.X - Min.X + 40000.f) / MapCellSize), 1, 400);
	MapH = FMath::Clamp(FMath::CeilToInt32((Max.Y - Min.Y + 40000.f) / MapCellSize), 1, 400);
	const int32 N = MapW * MapH;
	for (const FABLayerDef& D : LayerDefs)
	{
		LayerMaps[LayerIndex(D.Layer, 0, D.bPerTeam)].SetNumZeroed(N);
		if (D.bPerTeam)
		{
			LayerMaps[LayerIndex(D.Layer, 1, true)].SetNumZeroed(N);
		}
	}
	if (!Terrain || !Terrain->HasTerrain())
	{
		return;
	}

	// Couches du terrain, fixes pour la bataille : bloquant, couvert, goulot, hauteur.
	const UABTerrainSettings* TS = Terrain->GetSettings();
	auto BlockedAt = [&](const FVector2D& P) -> float
	{
		const FABTerrainCell* C = Terrain->GetCell(P);
		if (!C)
		{
			return 0.f;
		}
		float B = 0.f;
		if (C->Water > 0 || C->Obstacle != 0)
		{
			B = 1.f;
		}
		if (Terrain->IsForest(P))
		{
			B = FMath::Max(B, 0.6f);
		}
		const float Steep = FMath::Abs(Terrain->GetSlope(P, FVector2D(1.f, 0.f), 200.f)) + FMath::Abs(Terrain->GetSlope(P, FVector2D(0.f, 1.f), 200.f));
		if (Steep > TS->SteepSlope)
		{
			B = FMath::Max(B, 0.8f);
		}
		return B;
	};
	TArray<float>& Blocked = LayerMaps[LayerIndex(EABLayer::Blocked, 0, false)];
	TArray<float>& Cover = LayerMaps[LayerIndex(EABLayer::Cover, 0, false)];
	TArray<float>& Choke = LayerMaps[LayerIndex(EABLayer::Choke, 0, false)];
	TArray<float>& High = LayerMaps[LayerIndex(EABLayer::HighGround, 0, false)];
	TArray<float>& Hollow = LayerMaps[LayerIndex(EABLayer::Hollow, 0, false)];
	TArray<float> Height;
	Height.SetNumZeroed(N);
	for (int32 Y = 0; Y < MapH; ++Y)
	{
		for (int32 X = 0; X < MapW; ++X)
		{
			const FVector2D C = MapOrigin + FVector2D((X + 0.5f) * MapCellSize, (Y + 0.5f) * MapCellSize);
			float B = 0.f;
			float Forest = 0.f;
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector2D P = C + FVector2D((K & 1) ? 200.f : -200.f, (K & 2) ? 200.f : -200.f);
				B += BlockedAt(P) * 0.25f;
				Forest += Terrain->IsForest(P) ? 0.25f : 0.f;
			}
			Blocked[Y * MapW + X] = B;
			Cover[Y * MapW + X] = Forest;
			Height[Y * MapW + X] = Terrain->GetHeight(C);
		}
	}
	// Goulot : deux côtés opposés bloqués à 2 cases. Hauteur : au-dessus de la moyenne des 8 voisins à 2 cases (3 m = 1).
	static const int32 DX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
	static const int32 DY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
	auto Cell = [&](int32 X, int32 Y) { return FMath::Clamp(Y, 0, MapH - 1) * MapW + FMath::Clamp(X, 0, MapW - 1); };
	for (int32 Y = 0; Y < MapH; ++Y)
	{
		for (int32 X = 0; X < MapW; ++X)
		{
			const int32 I = Y * MapW + X;
			if (Blocked[I] > 0.5f)
			{
				continue;
			}
			float Pairs = 0.f;
			float Mean = 0.f;
			for (int32 D = 0; D < 4; ++D)
			{
				const int32 A = Cell(X + DX[D] * 2, Y + DY[D] * 2);
				const int32 B = Cell(X + DX[D + 4] * 2, Y + DY[D + 4] * 2);
				Pairs += FMath::Min(Blocked[A], Blocked[B]);
				Mean += Height[A] + Height[B];
			}
			Choke[I] = FMath::Clamp(Pairs / 2.f, 0.f, 1.f);
			High[I] = FMath::Clamp((Height[I] - Mean / 8.f) / 300.f, 0.f, 1.f);
			Hollow[I] = FMath::Clamp((Mean / 8.f - Height[I]) / 300.f, 0.f, 1.f);
		}
	}
}

void UABBattleSubsystem::DecayInfluence(float Dt)
{
	if (MapW == 0)
	{
		return;
	}
	for (const FABLayerDef& D : LayerDefs)
	{
		if (D.HalfLife <= 0.f)
		{
			continue;
		}
		const float Keep = FMath::Pow(0.5f, Dt / D.HalfLife);
		for (int32 T = 0; T < (D.bPerTeam ? 2 : 1); ++T)
		{
			for (float& V : LayerMaps[LayerIndex(D.Layer, T, D.bPerTeam)])
			{
				V = V < 0.001f ? 0.f : V * Keep;
			}
		}
	}
}

void UABBattleSubsystem::RecountShieldBearers()
{
	if (MapW == 0)
	{
		return;
	}
	for (int32 T = 0; T < 2; ++T)
	{
		TArray<float>& M = LayerMaps[LayerIndex(EABLayer::ShieldBearers, T, true)];
		FMemory::Memzero(M.GetData(), M.Num() * sizeof(float));
	}
	for (const FABSoldier& O : Soldiers)
	{
		if (!O.IsActive() || O.Shield == EABShieldType::None)
		{
			continue;
		}
		const int32 X = FMath::FloorToInt32((O.Position.X - MapOrigin.X) / MapCellSize);
		const int32 Y = FMath::FloorToInt32((O.Position.Y - MapOrigin.Y) / MapCellSize);
		if (X >= 0 && Y >= 0 && X < MapW && Y < MapH)
		{
			// 8 porteurs dans la case = pleinement protégé.
			float& V = LayerMaps[LayerIndex(EABLayer::ShieldBearers, O.Team, true)][Y * MapW + X];
			V = FMath::Min(V + 0.125f, 1.f);
		}
	}
}

void UABBattleSubsystem::Stamp(EABInfluenceEvent Event, const FVector2D& P, int32 ActorTeam)
{
	if (MapW == 0)
	{
		return;
	}
	const int32 X = FMath::FloorToInt32((P.X - MapOrigin.X) / MapCellSize);
	const int32 Y = FMath::FloorToInt32((P.Y - MapOrigin.Y) / MapCellSize);
	for (const FABStampRule& R : StampRules)
	{
		if (R.Event != Event)
		{
			continue;
		}
		const FABLayerDef* Def = LayerDefs.FindByPredicate([&](const FABLayerDef& D) { return D.Layer == R.Layer; });
		if (!Def)
		{
			continue;
		}
		const int32 Team = R.bOnEnemyOfActor ? 1 - (ActorTeam & 1) : (ActorTeam & 1);
		TArray<float>& M = LayerMaps[LayerIndex(R.Layer, Team, Def->bPerTeam)];
		for (int32 DY = -R.Radius; DY <= R.Radius; ++DY)
		{
			for (int32 DX = -R.Radius; DX <= R.Radius; ++DX)
			{
				const int32 CX = X + DX;
				const int32 CY = Y + DY;
				if (CX < 0 || CY < 0 || CX >= MapW || CY >= MapH)
				{
					continue;
				}
				float& V = M[CY * MapW + CX];
				V = FMath::Min(V + R.Amount * ((DX == 0 && DY == 0) ? 1.f : 0.5f), Def->Max);
			}
		}
	}
}

void UABBattleSubsystem::PaintLayer(EABLayer Layer, int32 Team, const FVector2D& Center, float Radius, float Amount)
{
	if (MapW == 0)
	{
		return;
	}
	const FABLayerDef* Def = LayerDefs.FindByPredicate([&](const FABLayerDef& D) { return D.Layer == Layer; });
	if (!Def)
	{
		return;
	}
	TArray<float>& M = LayerMaps[LayerIndex(Layer, Team, Def->bPerTeam)];
	const int32 X0 = FMath::Max(FMath::FloorToInt32((Center.X - Radius - MapOrigin.X) / MapCellSize), 0);
	const int32 X1 = FMath::Min(FMath::FloorToInt32((Center.X + Radius - MapOrigin.X) / MapCellSize), MapW - 1);
	const int32 Y0 = FMath::Max(FMath::FloorToInt32((Center.Y - Radius - MapOrigin.Y) / MapCellSize), 0);
	const int32 Y1 = FMath::Min(FMath::FloorToInt32((Center.Y + Radius - MapOrigin.Y) / MapCellSize), MapH - 1);
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			const FVector2D C = MapOrigin + FVector2D((X + 0.5f) * MapCellSize, (Y + 0.5f) * MapCellSize);
			if (FVector2D::Distance(C, Center) <= Radius)
			{
				float& V = M[Y * MapW + X];
				V = FMath::Clamp(V + Amount, 0.f, Def->Max);
			}
		}
	}
}

float UABBattleSubsystem::LayerAt(EABLayer Layer, int32 Team, const FVector2D& P) const
{
	if (MapW == 0)
	{
		return 0.f;
	}
	const int32 X = FMath::FloorToInt32((P.X - MapOrigin.X) / MapCellSize);
	const int32 Y = FMath::FloorToInt32((P.Y - MapOrigin.Y) / MapCellSize);
	if (X < 0 || Y < 0 || X >= MapW || Y >= MapH)
	{
		return 0.f;
	}
	const bool bPerTeam = LayerMaps[LayerIndex(Layer, 1, true)].Num() > 0;	// une couche par camp a une seconde carte
	const TArray<float>& M = LayerMaps[LayerIndex(Layer, Team, bPerTeam)];
	return M.IsValidIndex(Y * MapW + X) ? M[Y * MapW + X] : 0.f;
}

EABMoverClass UABBattleSubsystem::MoverClassOf(const FABSoldier& S) const
{
	if (IsMounted(S))
	{
		return EABMoverClass::Rider;
	}
	return IsRanged(S) ? EABMoverClass::Ranged : EABMoverClass::Foot;
}

void UABBattleSubsystem::ComputeGates(const FABSoldier& S, FABInfluenceGates& Out) const
{
	for (const FABLayerWeight& W : LayerWeights)
	{
		if (W.Gate != EABLayer::Count)
		{
			Out.Value[static_cast<int32>(W.Gate)] = LayerAt(W.Gate, S.Team, S.Position);
		}
	}
}

float UABBattleSubsystem::LayerScore(const FABSoldier& S, EABMoverClass Class, const FVector2D& P, const FABInfluenceGates& Gates, bool bTargetNear) const
{
	float Sum = 0.f;
	for (const int32 Row : ClassRows[static_cast<int32>(Class)])
	{
		const FABLayerWeight& W = LayerWeights[Row];
		float Weight = Class == EABMoverClass::Foot ? W.Foot : (Class == EABMoverClass::Ranged ? W.Ranged : W.Rider);
		if (W.Gate != EABLayer::Count)
		{
			Weight *= FMath::Clamp(Gates.Value[static_cast<int32>(W.Gate)] / FMath::Max(W.GateSaturation, 0.01f), 0.f, 1.f);
			if (Weight == 0.f)
			{
				continue;
			}
		}
		if (bTargetNear)
		{
			Weight *= W.NearTargetFactor;
		}
		Sum += Weight * LayerAt(W.Layer, S.Team, P);
	}
	return Sum;
}

// Console : « ab.Paint <couche> <camp> <x> <y> <rayon> <quantité> » peint une couche à la main (Objective, HoldZone, AvoidZone, ou n'importe quelle autre) ;
// couche = numéro dans EABLayer (9 = Objective, 10 = HoldZone, 11 = AvoidZone). Sert de test en attendant l'interface du joueur.
static FAutoConsoleCommandWithWorldAndArgs CmdPaint(
	TEXT("ab.Paint"),
	TEXT("ab.Paint <couche> <camp> <x> <y> <rayon cm> <quantite> : peint une couche d'influence"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || Args.Num() < 6)
		{
			return;
		}
		if (UABBattleSubsystem* Battle = World->GetSubsystem<UABBattleSubsystem>())
		{
			const int32 Layer = FCString::Atoi(*Args[0]);
			if (Layer >= 0 && Layer < static_cast<int32>(EABLayer::Count))
			{
				Battle->PaintLayer(static_cast<EABLayer>(Layer), FCString::Atoi(*Args[1]),
					FVector2D(FCString::Atof(*Args[2]), FCString::Atof(*Args[3])), FCString::Atof(*Args[4]), FCString::Atof(*Args[5]));
			}
		}
	}));

// Contrôle et vulnérabilité, déduits de la carte de chaleur (recalculés tous les ControlRefreshSteps rafraîchissements).
// Contrôle = (chaleur alliée - chaleur ennemie) / (somme + 1) : +1 chez soi, -1 chez l'ennemi, 0 sur le front.
// Tension = plus faible des deux chaleurs, ramenée de 0 à 1 ; vulnérabilité = tension x (1 - |contrôle|) :
// fort là où les deux camps sont forts mais où aucun ne domine, c'est-à-dire une brèche possible.
void UABBattleSubsystem::UpdateControlLayers()
{
	if (MapW == 0 || HeatW == 0)
	{
		return;
	}
	if ((ControlStepCounter++ % FMath::Max(Tuning->ControlRefreshSteps, 1)) != 0)
	{
		return;
	}
	TArray<float>& C0 = LayerMaps[LayerIndex(EABLayer::Control, 0, true)];
	TArray<float>& C1 = LayerMaps[LayerIndex(EABLayer::Control, 1, true)];
	TArray<float>& Vuln = LayerMaps[LayerIndex(EABLayer::Vulnerability, 0, false)];
	if (C0.Num() != MapW * MapH || C1.Num() != MapW * MapH || Vuln.Num() != MapW * MapH)
	{
		return;
	}
	const float Ref = FMath::Max(Tuning->TensionRef, 0.01f);
	for (int32 Y = 0; Y < MapH; ++Y)
	{
		for (int32 X = 0; X < MapW; ++X)
		{
			const FVector2D P = MapOrigin + FVector2D((X + 0.5f) * MapCellSize, (Y + 0.5f) * MapCellSize);
			const float H0 = HeatAt(P, 0);
			const float H1 = HeatAt(P, 1);
			const float Control = (H0 - H1) / (H0 + H1 + 1.f);
			const float Low = FMath::Min(H0, H1);
			const float Tension = Low / (Low + Ref);
			const int32 I = Y * MapW + X;
			C0[I] = Control;
			C1[I] = -Control;
			Vuln[I] = Tension * (1.f - FMath::Abs(Control));
		}
	}
}

// Requête générique : la meilleure case autour du soldat selon sa table de poids (couches), à Radius au plus.
// Sert à tout comportement qui veut « où est-ce le mieux pour moi ici ? » (abri, brèche, renfort) : on lui ajoute
// juste des lignes à la table. Renvoie sa position s'il n'y a rien de mieux.
FVector2D UABBattleSubsystem::BestCellAround(const FABSoldier& S, float Radius, float& OutScore) const
{
	const EABMoverClass Class = MoverClassOf(S);
	FABInfluenceGates Gates;
	ComputeGates(S, Gates);
	FVector2D Best = S.Position;
	OutScore = LayerScore(S, Class, S.Position, Gates, false);
	float BestScore = OutScore;
	for (int32 Ring = 1; Ring <= 2; ++Ring)
	{
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector2D P = S.Position + FVector2D(1.f, 0.f).GetRotated(K * 45.f) * (Radius * Ring * 0.5f);
			// Un peu de distance coûte : à égalité on reste près.
			const float Score = LayerScore(S, Class, P, Gates, false) - 0.1f * Ring * 0.5f;
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = P;
			}
		}
	}
	OutScore = BestScore;
	return Best;
}
