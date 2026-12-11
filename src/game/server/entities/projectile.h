/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_SERVER_ENTITIES_PROJECTILE_H
#define GAME_SERVER_ENTITIES_PROJECTILE_H

#include <game/server/entity.h>

class CCharacter;

class CProjectile : public CEntity
{
public:
	CProjectile(
		CGameWorld *pGameWorld,
		int Type,
		int Owner,
		vec2 Pos,
		vec2 Dir,
		int Span,
		bool Freeze,
		bool Explosive,
		int SoundImpact,
		vec2 InitDir,
		int Layer = 0,
		int Number = 0);

	vec2 GetPos(float Time);

	CNetObj_Projectile NetInfoVanilla() const;
	bool NetIsInfoLegacyCompatible() const;
	CNetObj_DDRaceProjectile NetInfoLegacy(int SnappingClient);
	CNetObj_DDNetProjectile NetInfo(int SnappingClient);

	void Reset() override;
	void Tick() override;
	void TickPaused() override;
	void Snap(int SnappingClient) override;
	void SwapClients(int Client1, int Client2) override;

private:
	vec2 m_Direction;
	int m_LifeSpan;
	int m_Owner;
	int m_Type;
	int m_SoundImpact;
	int m_StartTick;
	bool m_Explosive;

	// DDRace

	CClientMask m_TeamMask;
	int m_Bouncing;
	bool m_Freeze;
	int m_TuneZone;
	bool m_BelongsToPracticeTeam;
	int m_DDRaceTeam;
	bool m_IsSolo;
	vec2 m_InitDir;

	// caught in a laser web: the projectile hangs in the air until the web releases it or somebody touches it
	bool m_Stuck = false;
	bool m_WebImmune = false; // set after the web released the projectile, so it isn't caught again
	int m_StuckEndTick = 0;
	vec2 m_StuckPos = vec2(0.0f, 0.0f);
	vec2 m_StuckDirection = vec2(0.0f, 0.0f);
	void StickToWeb(vec2 Pos);
	void TickStuck();
	void DetonateInWeb(CCharacter *pToucher);

public:
	void SetBouncing(int Value);

	bool CanCollide(int ClientId) override;
	int GetOwnerId() const override { return m_Owner; }
};

#endif
