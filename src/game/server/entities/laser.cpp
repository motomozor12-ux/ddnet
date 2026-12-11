/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "laser.h"

#include "character.h"

#include <engine/shared/config.h>
#include <engine/shared/protocol.h>

#include <generated/protocol.h>

#include <game/mapitems.h>
#include <game/server/gamecontext.h>
#include <game/server/gamemodes/ddnet.h>
#include <game/server/player.h>

CLaser::CLaser(CGameWorld *pGameWorld, vec2 Pos, vec2 Direction, float StartEnergy, int Owner, int Type) :
	CEntity(pGameWorld, CGameWorld::ENTTYPE_LASER, true)
{
	m_Pos = Pos;
	m_Number = 0;
	m_Layer = LAYER_GAME;
	m_Owner = Owner;
	m_Energy = StartEnergy;
	m_Dir = Direction;
	m_Bounces = 0;
	m_EvalTick = 0;
	m_TelePos = vec2(0, 0);
	m_WasTele = false;
	m_Type = Type;
	m_TeleportCancelled = false;
	m_IsBlueTeleport = false;
	m_ZeroEnergyBounceInLastTick = false;
	m_TuneZone = GameServer()->Collision()->IsTune(GameServer()->Collision()->GetMapIndex(m_Pos));
	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);
	m_BelongsToPracticeTeam = pOwnerChar && pOwnerChar->Teams()->IsPractice(pOwnerChar->Team());

	CPlayer *pOwnerPlayer = (Owner >= 0 && Owner < MAX_CLIENTS) ? GameServer()->m_apPlayers[m_Owner] : nullptr;
	m_InteractState.Init(Owner, pOwnerPlayer ? pOwnerPlayer->GetUniqueCid() : 0);
	SyncInteractState();
	GameWorld()->InsertEntity(this);
	DoBounce();
}

bool CLaser::HitCharacter(vec2 From, vec2 To)
{
	static const vec2 StackedLaserShotgunBugSpeed = vec2(-2147483648.0f, -2147483648.0f);
	SyncInteractState();
	vec2 At;
	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);
	CCharacter *pHit;
	bool pDontHitSelf = g_Config.m_SvOldLaser || (m_Bounces == 0 && !m_WasTele);

	if(pOwnerChar ? (!pOwnerChar->LaserHitDisabled() && m_Type == WEAPON_LASER) || (!pOwnerChar->ShotgunHitDisabled() && m_Type == WEAPON_SHOTGUN) : g_Config.m_SvHit)
		pHit = GameWorld()->IntersectCharacter(m_Pos, To, 0.f, At, pDontHitSelf ? pOwnerChar : nullptr, m_Owner);
	else
		pHit = GameWorld()->IntersectCharacter(m_Pos, To, 0.f, At, pDontHitSelf ? pOwnerChar : nullptr, m_Owner, pOwnerChar);

	if(!pHit || !m_InteractState.CanHit(GameServer(), pHit->GetPlayer()->GetCid()))
		return false;
	m_From = From;
	m_Pos = At;
	m_Energy = -1;
	if(m_Type == WEAPON_SHOTGUN)
	{
		float Strength = TuningList()[m_TuneZone].m_ShotgunStrength;
		const vec2 &HitPos = pHit->Core()->m_Pos;
		if(!g_Config.m_SvOldLaser)
		{
			if(m_PrevPos != HitPos)
			{
				pHit->AddVelocity(normalize(m_PrevPos - HitPos) * Strength);
			}
			else
			{
				pHit->SetRawVelocity(StackedLaserShotgunBugSpeed);
			}
		}
		else if(g_Config.m_SvOldLaser && pOwnerChar)
		{
			if(pOwnerChar->Core()->m_Pos != HitPos)
			{
				pHit->AddVelocity(normalize(pOwnerChar->Core()->m_Pos - HitPos) * Strength);
			}
			else
			{
				pHit->SetRawVelocity(StackedLaserShotgunBugSpeed);
			}
		}
		else
		{
			// Re-apply move restrictions as a part of 'shotgun bug' reproduction
			pHit->ApplyMoveRestrictions();
		}
	}
	else if(m_Type == WEAPON_LASER)
	{
		pHit->Unfreeze();
	}
	pHit->TakeDamage(vec2(0, 0), 0, m_Owner, m_Type);
	return true;
}

void CLaser::DoBounce()
{
	m_EvalTick = Server()->Tick();

	if(m_Energy < 0)
	{
		m_MarkedForDestroy = true;
		return;
	}
	m_PrevPos = m_Pos;
	vec2 Coltile;

	int Res;
	int z;

	if(m_WasTele)
	{
		m_PrevPos = m_TelePos;
		m_Pos = m_TelePos;
		m_TelePos = vec2(0, 0);
	}

	vec2 To = m_Pos + m_Dir * m_Energy;

	Res = GameServer()->Collision()->IntersectLineTeleWeapon(m_Pos, To, &Coltile, &To, &z);

	if(Res)
	{
		if(!HitCharacter(m_Pos, To))
		{
			// intersected
			m_From = m_Pos;
			m_Pos = To;

			vec2 TempPos = m_Pos;
			vec2 TempDir = m_Dir * 4.0f;

			int f = 0;
			if(Res == -1)
			{
				f = GameServer()->Collision()->GetTile(round_to_int(Coltile.x), round_to_int(Coltile.y));
				GameServer()->Collision()->SetCollisionAt(round_to_int(Coltile.x), round_to_int(Coltile.y), TILE_SOLID);
			}
			GameServer()->Collision()->MovePoint(&TempPos, &TempDir, 1.0f, nullptr);
			if(Res == -1)
			{
				GameServer()->Collision()->SetCollisionAt(round_to_int(Coltile.x), round_to_int(Coltile.y), f);
			}
			m_Pos = TempPos;
			m_Dir = normalize(TempDir);

			const float Distance = distance(m_From, m_Pos);
			// Prevent infinite bounces
			if(Distance == 0.0f && m_ZeroEnergyBounceInLastTick)
			{
				m_Energy = -1;
			}
			else
			{
				m_Energy -= Distance + GameServer()->TuningList()[m_TuneZone].m_LaserBounceCost;
			}
			m_ZeroEnergyBounceInLastTick = Distance == 0.0f;

			if(Res == TILE_TELEINWEAPON && !GameServer()->Collision()->TeleOuts(z - 1).empty())
			{
				int TeleOut = GameServer()->m_World.m_Core.RandomOr0(GameServer()->Collision()->TeleOuts(z - 1).size());
				m_TelePos = GameServer()->Collision()->TeleOuts(z - 1)[TeleOut];
				m_WasTele = true;
			}
			else
			{
				m_Bounces++;
				m_WasTele = false;
			}

			int BounceNum = TuningList()[m_TuneZone].m_LaserBounceNum;

			if(m_Bounces > BounceNum)
				m_Energy = -1;

			GameServer()->CreateSound(m_Pos, SOUND_LASER_BOUNCE, m_InteractState.CanSeeMask(GameServer()));
		}
	}
	else
	{
		if(!HitCharacter(m_Pos, To))
		{
			m_From = m_Pos;
			m_Pos = To;
			m_Energy = -1;
		}
	}

	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);
	if(m_Owner >= 0 && m_Energy <= 0 && !m_TeleportCancelled && pOwnerChar &&
		pOwnerChar->IsAlive() && pOwnerChar->HasTelegunLaser() && m_Type == WEAPON_LASER)
	{
		vec2 PossiblePos;
		bool Found = false;

		// Check if the laser hits a player.
		bool DontHitSelf = g_Config.m_SvOldLaser || (m_Bounces == 0 && !m_WasTele);
		vec2 At;
		CCharacter *pHit;
		if(pOwnerChar ? (!pOwnerChar->LaserHitDisabled() && m_Type == WEAPON_LASER) : g_Config.m_SvHit)
			pHit = GameServer()->m_World.IntersectCharacter(m_Pos, To, 0.f, At, DontHitSelf ? pOwnerChar : nullptr, m_Owner);
		else
			pHit = GameServer()->m_World.IntersectCharacter(m_Pos, To, 0.f, At, DontHitSelf ? pOwnerChar : nullptr, m_Owner, pOwnerChar);

		if(pHit)
			Found = GetNearestAirPosPlayer(pHit->m_Pos, &PossiblePos);
		else
			Found = GetNearestAirPos(m_Pos, m_From, &PossiblePos);

		if(Found)
		{
			pOwnerChar->m_TeleGunPos = PossiblePos;
			pOwnerChar->m_TeleGunTeleport = true;
			pOwnerChar->m_IsBlueTeleGunTeleport = m_IsBlueTeleport;
		}
	}
	else if(m_Owner >= 0)
	{
		int MapIndex = GameServer()->Collision()->GetPureMapIndex(Coltile);
		int TileFIndex = GameServer()->Collision()->GetFrontTileIndex(MapIndex);
		bool IsSwitchTeleGun = GameServer()->Collision()->GetSwitchType(MapIndex) == TILE_ALLOW_TELE_GUN;
		bool IsBlueSwitchTeleGun = GameServer()->Collision()->GetSwitchType(MapIndex) == TILE_ALLOW_BLUE_TELE_GUN;
		int IsTeleInWeapon = GameServer()->Collision()->IsTeleportWeapon(MapIndex);

		if(!IsTeleInWeapon)
		{
			if(IsSwitchTeleGun || IsBlueSwitchTeleGun)
			{
				// Delay specifies which weapon the tile should work for.
				// Delay = 0 means all.
				const int Delay = GameServer()->Collision()->GetSwitchDelay(MapIndex);

				if((Delay != 3 && Delay != 0) && m_Type == WEAPON_LASER)
				{
					IsSwitchTeleGun = IsBlueSwitchTeleGun = false;
				}
			}

			m_IsBlueTeleport = TileFIndex == TILE_ALLOW_BLUE_TELE_GUN || IsBlueSwitchTeleGun;

			// Teleport is canceled if the last bounce tile is not a TILE_ALLOW_TELE_GUN.
			// Teleport also works if laser didn't bounce.
			m_TeleportCancelled =
				m_Type == WEAPON_LASER && (TileFIndex != TILE_ALLOW_TELE_GUN && TileFIndex != TILE_ALLOW_BLUE_TELE_GUN && !IsSwitchTeleGun && !IsBlueSwitchTeleGun);
		}
	}
}

void CLaser::Reset()
{
	m_MarkedForDestroy = true;
}

void CLaser::Tick()
{
	SyncInteractState();
	if((g_Config.m_SvDestroyLasersOnDeath || m_BelongsToPracticeTeam) && m_Owner >= 0)
	{
		CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);
		if(!(pOwnerChar && pOwnerChar->IsAlive()))
		{
			Reset();
		}
	}

	float Delay = TuningList()[m_TuneZone].m_LaserBounceDelay;
	if((Server()->Tick() - m_EvalTick) > (Server()->TickSpeed() * Delay / 1000.0f))
		DoBounce();
}

void CLaser::TickPaused()
{
	++m_EvalTick;
}

void CLaser::Snap(int SnappingClient)
{
	if((NetworkClipped(SnappingClient) && NetworkClipped(SnappingClient, m_From)) || !GetId().has_value())
		return;

	if(SnappingClient != SERVER_DEMO_CLIENT && !m_InteractState.CanSee(GameServer(), SnappingClient))
		return;

	int SnappingClientVersion = GameServer()->GetClientVersion(SnappingClient);
	int LaserType = m_Type == WEAPON_LASER ? LASERTYPE_RIFLE : (m_Type == WEAPON_SHOTGUN ? LASERTYPE_SHOTGUN : -1);

	GameServer()->SnapLaserObject(CSnapContext(SnappingClientVersion, Server()->IsSixup(SnappingClient), SnappingClient), GetId().value(),
		m_Pos, m_From, m_EvalTick, m_Owner, LaserType, 0, m_Number);
}

void CLaser::SwapClients(int Client1, int Client2)
{
	m_Owner = m_Owner == Client1 ? Client2 : (m_Owner == Client2 ? Client1 : m_Owner);
}

void CLaser::SyncInteractState()
{
	CPlayer *pOwnerPlayer = (m_Owner >= 0 && m_Owner < MAX_CLIENTS) ? GameServer()->m_apPlayers[m_Owner] : nullptr;
	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);

	// as long as the owner is connected
	// refill the state on tick
	// as soon as the owner disconnects keep that state
	if(pOwnerPlayer)
	{
		bool NoHitOthers = g_Config.m_SvHit == 0;
		if(pOwnerChar)
			NoHitOthers = (m_Type == WEAPON_LASER && pOwnerChar->LaserHitDisabled()) || (m_Type == WEAPON_SHOTGUN && pOwnerChar->ShotgunHitDisabled());
		bool NoHitSelf = g_Config.m_SvOldLaser || (m_Bounces == 0 && !m_WasTele);
		m_InteractState.FillOwnerConnected(
			pOwnerChar && pOwnerChar->IsAlive(),
			pOwnerPlayer ? GameServer()->GetDDRaceTeam(m_Owner) : 0,
			pOwnerChar && pOwnerChar->Core()->m_Solo,
			NoHitOthers,
			NoHitSelf);
	}
	else
	{
		m_InteractState.FillOwnerDisconnected();
	}
}

// ---------------------------------------------------------------------------
// Laser Web
// ---------------------------------------------------------------------------

static constexpr float WEB_PENDING_SECONDS = 30.0f; // flash of a lone first shot
static constexpr float WEB_STRAND_SECONDS = 15.0f; // web between two surface points, flashes vanish with it
static constexpr float WEB_ROPE_SURFACE_SECONDS = 7.5f; // player held by a surface point
static constexpr float WEB_ROPE_LINK_SECONDS = 15.0f; // two players linked together
static constexpr int WEB_BEAM_TICKS = 6;
static constexpr float WEB_SLOW_FACTOR = 0.6f; // velocity multiplier per tick while inside a strand
static constexpr float WEB_STRAND_RADIUS = 20.0f; // how close to the strand a player has to be to get slowed down
static constexpr float WEB_MIN_STRAND_LENGTH = 16.0f; // shorter strands are ignored
static constexpr float WEB_MIN_ROPE_LENGTH = 32.0f;
static constexpr float WEB_MAX_PULL = 64.0f; // maximum correction in units per tick when a rope reels a player in

static int WebTicks(CGameWorld *pWorld, float Seconds)
{
	return maximum(1, round_to_int(Seconds * pWorld->Server()->TickSpeed()));
}

static vec2 WebLimitLength(vec2 Vec, float Max)
{
	const float Len = length(Vec);
	return Len > Max ? Vec / Len * Max : Vec;
}

// Does the path P0 -> P1 cross or come closer than Radius to the web segment A -> B?
static bool WebSegmentHit(vec2 P0, vec2 P1, vec2 A, vec2 B, float Radius, vec2 *pOutPos)
{
	const vec2 R = P1 - P0;
	const vec2 S = B - A;
	const float Denom = R.x * S.y - R.y * S.x;
	if(absolute(Denom) > 1e-6f)
	{
		const vec2 QP = A - P0;
		const float T = (QP.x * S.y - QP.y * S.x) / Denom;
		const float U = (QP.x * R.y - QP.y * R.x) / Denom;
		if(T >= 0.0f && T <= 1.0f && U >= 0.0f && U <= 1.0f)
		{
			*pOutPos = P0 + R * T;
			return true;
		}
	}

	vec2 Closest;
	// the path ends close to the web
	if(closest_point_on_line(A, B, P1, Closest) && distance(Closest, P1) <= Radius)
	{
		*pOutPos = P1;
		return true;
	}
	if(closest_point_on_line(A, B, P0, Closest) && distance(Closest, P0) <= Radius)
	{
		*pOutPos = P0;
		return true;
	}
	// an end of the web is close to the path
	if(closest_point_on_line(P0, P1, A, Closest) && distance(Closest, A) <= Radius)
	{
		*pOutPos = Closest;
		return true;
	}
	if(closest_point_on_line(P0, P1, B, Closest) && distance(Closest, B) <= Radius)
	{
		*pOutPos = Closest;
		return true;
	}
	return false;
}

CLaserWeb::CLaserWeb(CGameWorld *pGameWorld, int Kind, int Owner, int LifeTicks) :
	CEntity(pGameWorld, CGameWorld::ENTTYPE_LASERWEB, true)
{
	m_Kind = Kind;
	m_Owner = Owner;
	m_Number = 0;
	m_Layer = LAYER_GAME;
	m_StartTick = Server()->Tick();
	m_EndTick = m_StartTick + maximum(1, LifeTicks);
	m_MaxLen = 0.0f;
	m_BeamFrom = vec2(0.0f, 0.0f);
	m_BeamTo = vec2(0.0f, 0.0f);
	m_Team = GameServer()->GetDDRaceTeam(Owner);
	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(Owner);
	m_TeamMask = pOwnerChar ? pOwnerChar->TeamMask() : CClientMask().set();

	GameWorld()->InsertEntity(this);
}

CLaserWeb::~CLaserWeb()
{
	for(auto &FlashId : m_aFlashId)
	{
		if(FlashId.has_value())
			Server()->SnapFreeId(FlashId.value());
	}
}

void CLaserWeb::AllocFlashIds(int Count)
{
	for(int i = 0; i < Count && i < 2; i++)
		m_aFlashId[i] = Server()->SnapNewId();
}

CCharacter *CLaserWeb::AnchorCharacter(int Index)
{
	if(!m_aAnchor[Index].m_IsPlayer)
		return nullptr;
	CCharacter *pChr = GameServer()->GetPlayerChar(m_aAnchor[Index].m_ClientId);
	return pChr && pChr->IsAlive() ? pChr : nullptr;
}

void CLaserWeb::Reset()
{
	m_MarkedForDestroy = true;
}

void CLaserWeb::TickPaused()
{
	++m_StartTick;
	++m_EndTick;
}

void CLaserWeb::SwapClients(int Client1, int Client2)
{
	m_Owner = m_Owner == Client1 ? Client2 : (m_Owner == Client2 ? Client1 : m_Owner);
	for(SAnchor &Anchor : m_aAnchor)
	{
		if(Anchor.m_IsPlayer)
			Anchor.m_ClientId = Anchor.m_ClientId == Client1 ? Client2 : (Anchor.m_ClientId == Client2 ? Client1 : Anchor.m_ClientId);
	}
}

void CLaserWeb::Tick()
{
	if(Server()->Tick() >= m_EndTick)
	{
		m_MarkedForDestroy = true;
		return;
	}
	if(m_Kind == KIND_BEAM)
		return;

	CCharacter *pOwnerChar = GameServer()->GetPlayerChar(m_Owner);
	if(pOwnerChar && pOwnerChar->IsAlive())
	{
		m_TeamMask = pOwnerChar->TeamMask();
		m_Team = GameServer()->GetDDRaceTeam(m_Owner);
	}

	switch(m_Kind)
	{
	case KIND_PENDING:
		if(m_aAnchor[0].m_IsPlayer && !AnchorCharacter(0))
			m_MarkedForDestroy = true;
		break;
	case KIND_STRAND:
		TickStrand();
		break;
	case KIND_ROPE:
		TickRope();
		break;
	}
}

void CLaserWeb::TickStrand()
{
	const vec2 A = m_aAnchor[0].m_Pos;
	const vec2 B = m_aAnchor[1].m_Pos;

	CGameWorld::CEntityIterator Iterator(GameWorld(), CGameWorld::ENTTYPE_CHARACTER);
	while(CCharacter *pChr = static_cast<CCharacter *>(Iterator.Next()))
	{
		if(!pChr->IsAlive() || pChr->IsPaused())
			continue;
		const int ClientId = pChr->GetPlayer()->GetCid();
		if(ClientId != m_Owner && !pChr->CanCollide(m_Owner))
			continue;

		vec2 Closest;
		if(!closest_point_on_line(A, B, pChr->m_Pos, Closest))
			Closest = A;
		if(distance(Closest, pChr->m_Pos) > WEB_STRAND_RADIUS)
			continue;

		// This runs after the character tick but before it moves, so the slow down applies right away.
		// It only lasts as long as the player stays inside the web.
		pChr->SetRawVelocity(pChr->Core()->m_Vel * WEB_SLOW_FACTOR);
	}
}

void CLaserWeb::TickRope()
{
	// anchor 0 is always a player, anchor 1 is a player or a point on a surface
	CCharacter *apChr[2] = {AnchorCharacter(0), AnchorCharacter(1)};
	for(int i = 0; i < 2; i++)
	{
		if(m_aAnchor[i].m_IsPlayer && !apChr[i])
		{
			m_MarkedForDestroy = true;
			return;
		}
		if(apChr[i])
			m_aAnchor[i].m_Pos = apChr[i]->m_Pos;
	}

	// The position where each player will end up after this tick is Pos + Vel. If that is further
	// away than the rope allows, the velocity is changed so that the player ends up on the rope length.
	const vec2 Pos0 = apChr[0]->Core()->m_Pos;
	vec2 Target0 = Pos0 + apChr[0]->Core()->m_Vel;

	if(apChr[1])
	{
		const vec2 Pos1 = apChr[1]->Core()->m_Pos;
		vec2 Target1 = Pos1 + apChr[1]->Core()->m_Vel;

		const vec2 Diff = Target0 - Target1;
		const float Len = length(Diff);
		if(Len > m_MaxLen)
		{
			const vec2 Dir = Diff / Len;
			const float Half = (Len - m_MaxLen) * 0.5f;
			Target0 -= Dir * Half;
			Target1 += Dir * Half;
			apChr[0]->SetRawVelocity(WebLimitLength(Target0 - Pos0, WEB_MAX_PULL));
			apChr[1]->SetRawVelocity(WebLimitLength(Target1 - Pos1, WEB_MAX_PULL));
		}
	}
	else
	{
		const vec2 Diff = Target0 - m_aAnchor[1].m_Pos;
		const float Len = length(Diff);
		if(Len > m_MaxLen)
		{
			Target0 = m_aAnchor[1].m_Pos + Diff / Len * m_MaxLen;
			apChr[0]->SetRawVelocity(WebLimitLength(Target0 - Pos0, WEB_MAX_PULL));
		}
	}
}

void CLaserWeb::SnapFlash(int SnappingClient, const CSnapContext &Context, std::optional<int> Id, vec2 Pos)
{
	if(!Id.has_value() || NetworkClipped(SnappingClient, Pos))
		return;
	// a laser without length is shown as the blue flash
	GameServer()->SnapLaserObject(Context, Id.value(), Pos, Pos, m_StartTick, m_Owner, LASERTYPE_RIFLE, 0, 0);
}

void CLaserWeb::SnapLine(int SnappingClient, const CSnapContext &Context, vec2 From, vec2 To)
{
	if(!GetId().has_value() || NetworkClippedLine(SnappingClient, From, To))
		return;
	GameServer()->SnapLaserObject(Context, GetId().value(), To, From, m_StartTick, m_Owner, LASERTYPE_RIFLE, 0, 0);
}

void CLaserWeb::Snap(int SnappingClient)
{
	if(!GetId().has_value())
		return;
	if(SnappingClient != SERVER_DEMO_CLIENT && !m_TeamMask.test(SnappingClient))
		return;

	const CSnapContext Context(GameServer()->GetClientVersion(SnappingClient), Server()->IsSixup(SnappingClient), SnappingClient);

	// players that are part of a rope are followed live
	vec2 aPos[2] = {m_aAnchor[0].m_Pos, m_aAnchor[1].m_Pos};
	for(int i = 0; i < 2; i++)
	{
		if(m_aAnchor[i].m_IsPlayer && m_Kind == KIND_ROPE)
		{
			CCharacter *pChr = AnchorCharacter(i);
			if(pChr)
				aPos[i] = pChr->m_Pos;
		}
	}

	switch(m_Kind)
	{
	case KIND_BEAM:
		SnapLine(SnappingClient, Context, m_BeamFrom, m_BeamTo);
		break;
	case KIND_PENDING:
		// a player that was hit first has no flash, only a point on a surface does
		if(!m_aAnchor[0].m_IsPlayer && !NetworkClipped(SnappingClient, aPos[0]))
			GameServer()->SnapLaserObject(Context, GetId().value(), aPos[0], aPos[0], m_StartTick, m_Owner, LASERTYPE_RIFLE, 0, 0);
		break;
	case KIND_STRAND:
		SnapLine(SnappingClient, Context, aPos[0], aPos[1]);
		SnapFlash(SnappingClient, Context, m_aFlashId[0], aPos[0]);
		SnapFlash(SnappingClient, Context, m_aFlashId[1], aPos[1]);
		break;
	case KIND_ROPE:
		SnapLine(SnappingClient, Context, aPos[0], aPos[1]);
		if(!m_aAnchor[1].m_IsPlayer)
			SnapFlash(SnappingClient, Context, m_aFlashId[0], aPos[1]);
		break;
	}
}

bool CLaserWeb::FindStrandHit(CGameWorld *pWorld, int DDRaceTeam, vec2 P0, vec2 P1, float Radius, vec2 *pOutPos)
{
	CGameWorld::CEntityIterator Iterator(pWorld, CGameWorld::ENTTYPE_LASERWEB);
	while(CEntity *pEnt = Iterator.Next())
	{
		CLaserWeb *pWeb = static_cast<CLaserWeb *>(pEnt);
		if(pWeb->m_Kind != KIND_STRAND || pWeb->m_MarkedForDestroy || pWeb->m_Team != DDRaceTeam)
			continue;
		if(WebSegmentHit(P0, P1, pWeb->m_aAnchor[0].m_Pos, pWeb->m_aAnchor[1].m_Pos, Radius, pOutPos))
			return true;
	}
	return false;
}

void CLaserWeb::Shoot(CCharacter *pOwner, vec2 Start, vec2 Direction)
{
	CGameWorld *pWorld = pOwner->GameWorld();
	CGameContext *pGameServer = pOwner->GameServer();
	const int OwnerId = pOwner->GetPlayer()->GetCid();
	const CClientMask TeamMask = pOwner->TeamMask();

	// the beam is a laser rifle shot that doesn't bounce
	const float Reach = pOwner->GetTuning(pOwner->m_TuneZone)->m_LaserReach;
	const vec2 End = Start + Direction * Reach;
	vec2 WallHit = End;
	vec2 BeforeWall = End;
	const bool HitWall = pOwner->Collision()->IntersectLine(Start, End, &WallHit, &BeforeWall) != 0;
	const vec2 FreeEnd = HitWall ? BeforeWall : End;

	vec2 PlayerHitPos = FreeEnd;
	CCharacter *pHit = pWorld->IntersectCharacter(Start, FreeEnd, 0.0f, PlayerHitPos, pOwner, OwnerId);

	CLaserWeb *pBeam = new CLaserWeb(pWorld, KIND_BEAM, OwnerId, WEB_BEAM_TICKS);
	pBeam->m_BeamFrom = Start;
	pBeam->m_BeamTo = pHit ? PlayerHitPos : FreeEnd;
	pGameServer->CreateSound(Start, SOUND_LASER_FIRE, TeamMask);

	SAnchor New;
	if(pHit)
	{
		New.m_IsPlayer = true;
		New.m_ClientId = pHit->GetPlayer()->GetCid();
		New.m_Pos = pHit->m_Pos;
	}
	else if(HitWall)
	{
		New.m_Pos = BeforeWall;
	}
	else
	{
		return; // nothing was hit
	}

	auto MakePending = [&](const SAnchor &Anchor) {
		CLaserWeb *pPending = new CLaserWeb(pWorld, KIND_PENDING, OwnerId, WebTicks(pWorld, WEB_PENDING_SECONDS));
		pPending->m_aAnchor[0] = Anchor;
		pGameServer->CreateSound(Anchor.m_Pos, Anchor.m_IsPlayer ? SOUND_HOOK_ATTACH_PLAYER : SOUND_HOOK_ATTACH_GROUND, TeamMask);
	};

	// look for the first anchor of this owner
	CLaserWeb *pFirst = nullptr;
	{
		CGameWorld::CEntityIterator Iterator(pWorld, CGameWorld::ENTTYPE_LASERWEB);
		while(CEntity *pEnt = Iterator.Next())
		{
			CLaserWeb *pWeb = static_cast<CLaserWeb *>(pEnt);
			if(pWeb->m_Kind == KIND_PENDING && pWeb->m_Owner == OwnerId && !pWeb->m_MarkedForDestroy)
			{
				pFirst = pWeb;
				break;
			}
		}
	}
	if(pFirst && pFirst->m_aAnchor[0].m_IsPlayer)
	{
		CCharacter *pFirstChr = pFirst->AnchorCharacter(0);
		if(pFirstChr)
		{
			pFirst->m_aAnchor[0].m_Pos = pFirstChr->m_Pos;
		}
		else
		{
			// the player that was hit first is gone
			pFirst->m_MarkedForDestroy = true;
			pFirst = nullptr;
		}
	}

	if(!pFirst)
	{
		MakePending(New);
		return;
	}

	const SAnchor Old = pFirst->m_aAnchor[0];

	if(Old.m_IsPlayer && New.m_IsPlayer && Old.m_ClientId == New.m_ClientId)
		return; // the same player twice, keep waiting for a different target

	if(!Old.m_IsPlayer && !New.m_IsPlayer)
	{
		pFirst->m_MarkedForDestroy = true;
		if(distance(Old.m_Pos, New.m_Pos) < WEB_MIN_STRAND_LENGTH)
		{
			// too short for a web, the new point becomes the first one
			MakePending(New);
			return;
		}

		CLaserWeb *pStrand = new CLaserWeb(pWorld, KIND_STRAND, OwnerId, WebTicks(pWorld, WEB_STRAND_SECONDS));
		pStrand->m_aAnchor[0] = Old;
		pStrand->m_aAnchor[1] = New;
		pStrand->AllocFlashIds(2);
		pGameServer->CreateSound(New.m_Pos, SOUND_HOOK_ATTACH_GROUND, TeamMask);
		return;
	}

	// at least one player: the player is always anchor 0
	const bool BothPlayers = Old.m_IsPlayer && New.m_IsPlayer;
	const SAnchor &PlayerAnchor = Old.m_IsPlayer ? Old : New;
	const SAnchor &OtherAnchor = Old.m_IsPlayer ? New : Old;

	pFirst->m_MarkedForDestroy = true;
	CLaserWeb *pRope = new CLaserWeb(pWorld, KIND_ROPE, OwnerId, WebTicks(pWorld, BothPlayers ? WEB_ROPE_LINK_SECONDS : WEB_ROPE_SURFACE_SECONDS));
	pRope->m_aAnchor[0] = PlayerAnchor;
	pRope->m_aAnchor[1] = OtherAnchor;
	pRope->m_MaxLen = maximum(WEB_MIN_ROPE_LENGTH, distance(PlayerAnchor.m_Pos, OtherAnchor.m_Pos));
	pRope->AllocFlashIds(BothPlayers ? 0 : 1);
	pGameServer->CreateSound(New.m_Pos, New.m_IsPlayer ? SOUND_HOOK_ATTACH_PLAYER : SOUND_HOOK_ATTACH_GROUND, TeamMask);
}
