/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_SERVER_ENTITIES_LASER_H
#define GAME_SERVER_ENTITIES_LASER_H

#include <game/server/entity.h>
#include <game/server/interactions.h>

#include <optional>

class CCharacter;
struct CSnapContext;

class CLaser : public CEntity
{
public:
	CLaser(CGameWorld *pGameWorld, vec2 Pos, vec2 Direction, float StartEnergy, int Owner, int Type);

	void Reset() override;
	void Tick() override;
	void TickPaused() override;
	void Snap(int SnappingClient) override;
	void SwapClients(int Client1, int Client2) override;

	int GetOwnerId() const override { return m_Owner; }

protected:
	bool HitCharacter(vec2 From, vec2 To);
	void DoBounce();

private:
	vec2 m_From;
	vec2 m_Dir;
	vec2 m_TelePos;
	bool m_WasTele;
	float m_Energy;
	int m_Bounces;
	int m_EvalTick;
	int m_Owner;
	bool m_ZeroEnergyBounceInLastTick;
	CInteractions m_InteractState;

	// DDRace

	vec2 m_PrevPos;
	int m_Type;
	int m_TuneZone;
	bool m_TeleportCancelled;
	bool m_IsBlueTeleport;
	bool m_BelongsToPracticeTeam;
	void SyncInteractState();
};

/*
	Laser Web (extra weapon, slot 8)

	The weapon fires a non bouncing laser rifle beam. What the beam hits is remembered
	as an "anchor" (a point on a surface or a player). The second shot of the same
	owner pairs up with the first one:
	  surface + surface -> strand: a web between two flashes, slows down everybody inside it
	                       and catches gun / grenade projectiles
	  player  + surface -> rope: the player can't get further away than when he was hit
	  player  + player  -> rope: both players can't get further apart than when they were hit
*/
class CLaserWeb : public CEntity
{
public:
	enum
	{
		KIND_BEAM = 0, // the visible shot, lives only a few ticks
		KIND_PENDING, // first anchor, waits for the second shot
		KIND_STRAND, // surface <-> surface
		KIND_ROPE, // player <-> surface, player <-> player
	};

	struct SAnchor
	{
		bool m_IsPlayer = false;
		int m_ClientId = -1;
		vec2 m_Pos = vec2(0.0f, 0.0f);
	};

	CLaserWeb(CGameWorld *pGameWorld, int Kind, int Owner, int LifeTicks);
	~CLaserWeb() override;

	void Reset() override;
	void Tick() override;
	void TickPaused() override;
	void Snap(int SnappingClient) override;
	void SwapClients(int Client1, int Client2) override;

	int GetOwnerId() const override { return m_Owner; }

	// Fires one web shot for pOwner, called by CCharacter
	static void Shoot(CCharacter *pOwner, vec2 Start, vec2 Direction);

	// Checks if the path P0 -> P1 touches a strand of the given DDRace team
	static bool FindStrandHit(CGameWorld *pWorld, int DDRaceTeam, vec2 P0, vec2 P1, float Radius, vec2 *pOutPos);

private:
	int m_Kind;
	int m_Owner;
	int m_Team;
	int m_StartTick;
	int m_EndTick;
	float m_MaxLen;
	SAnchor m_aAnchor[2];
	vec2 m_BeamFrom;
	vec2 m_BeamTo;
	CClientMask m_TeamMask;
	std::optional<int> m_aFlashId[2];

	void AllocFlashIds(int Count);
	CCharacter *AnchorCharacter(int Index);
	void TickStrand();
	void TickRope();
	void SnapFlash(int SnappingClient, const CSnapContext &Context, std::optional<int> Id, vec2 Pos);
	void SnapLine(int SnappingClient, const CSnapContext &Context, vec2 From, vec2 To);
};

#endif
