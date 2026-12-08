//============================================================================================================
//
//  SS2R Co-op Achievements  (mp_achievements.nut)
//
//  Needs the native part (winhttp.dll) on every player's machine: it removes the engine's
//  "no achievements in a network game" check. This script then fixes WHO gets each achievement:
//
//    * Story / progress achievements fire on whichever machine runs the trigger (usually the host).
//      They are relayed to every player in the session.
//    * Career and ending achievements are turned into an event; every player unlocks the one that
//      matches their own Service branch.
//    * Kill achievements are evaluated by Nightdive's allobjs module only for the local player
//      ("Player"). Kills made by other players are detected here and sent to the killer, whose
//      machine checks the killer-side conditions (psi active, fusion cannon modification).
//    * Archivist is checked on every machine from the AudioLogCount quest variable.
//
//  Needs Nightdive's own "System Shock 2: 25th Anniversary Remaster" mod enabled (it provides the ND
//  script library this file builds on).
//
//  Nothing here does anything in single player.
//  All decisions are printed to kexengine.log with the prefix [MPAch].
//
//============================================================================================================

print("[MPAch] mp_achievements.nut 0.0.1 loading");

if (!("ND" in getroottable()) || !("g_PlayerCore" in ::ND)) {
	print("[MPAch] Nightdive's remaster mod (ND script library) is not loaded - co-op achievements disabled");
	return;
}

::MPAch <- {
	VERSION = "0.0.1",

	// Relayed to everyone in the session when any machine unlocks them.
	SHARED = {
		SS2R_LITTLE_REBELLION = true,
		SS2R_WELCOME_ABOARD_SOLDIER = true,
		SS2R_INTO_THE_GUTS = true,
		SS2R_HARD_REBOOT = true,
		SS2R_ANTITOXIN = true,
		SS2R_BACKDOOR_ATTACK = true,
		SS2R_PRIM_DATA_LOOP_COMP = true,
		SS2R_MIND_BLOWING = true,
		SS2R_EGG_HUNT = true,
		SS2R_JOIN_US = true,
		SS2R_IM_A_LOVER = true,
		SS2R_DEUS_EX_MACHINA = true,
		SS2R_ARCHIVIST = true,
		SS2R_STRANGE_BEDFELLOWS = true,
	},

	// Service property: 0 = Marines, 1 = Navy, 2 = OSA
	CAREER_BY_SERVICE = ["SS2R_MARINES_CHOSEN", "SS2R_NAVY_CHOSEN", "SS2R_OSA_CHOSEN"],
	FINISH_BY_SERVICE = ["SS2R_CAPTAIN_M_MAX", "SS2R_STRIKER_N_MAX", "SS2R_MASTERMIND_O_MAX"],

	// SystemShock2Remastered.exe unlocks Archivist when AudioLogCount reaches this (0x8b).
	ARCHIVIST_LOGS = 139,

	// "You can't see me": the allobjs module calls ShockPsi.IsInvisibleWithGracePeriod(200).
	INVISIBLE_GRACE_MS = 200,

	m_archivistDone = false,
};

//------------------------------------------------------------------------------------------------------------
//  helpers
//------------------------------------------------------------------------------------------------------------
function MPAch::Log(text)
{
	print("[MPAch] " + text);
}

function MPAch::IsMP()
{
	return Networking.IsMultiplayer();
}

function MPAch::Role()
{
	if (!Networking.IsMultiplayer()) return "single";
	return (Networking.AmHost() ? "host" : "client") + " p" + Networking.MyPlayerNum();
}

function MPAch::LocalPlayer()
{
	if (Networking.IsMultiplayer()) {
		return Networking.PlayerNumToObj(Networking.MyPlayerNum());
	}
	return Object.Named("Player");
}

function MPAch::PlayerLabel(obj)
{
	if (!Networking.IsMultiplayer()) return "" + obj;
	return "p" + Networking.ObjToPlayerNum(obj) + "(" + obj + ")";
}

function MPAch::Split(text, sep)
{
	local out = [];
	local start = 0;
	while (true) {
		local i = text.find(sep, start);
		if (i == null) {
			if (start < text.len()) out.push(text.slice(start));
			break;
		}
		if (i > start) out.push(text.slice(start, i));
		start = i + sep.len();
	}
	return out;
}

function MPAch::Join(arr, sep)
{
	local s = "";
	foreach (i, v in arr) {
		if (i > 0) s += sep;
		s += v;
	}
	return s;
}

// Unlock on THIS machine, for this machine's Steam user. Bypasses our wrapper.
function MPAch::RealUnlock(id, why)
{
	MPAch.Log(MPAch.Role() + ": unlock " + id + " (" + why + ")");
	return ::MPAch_RealSocial.UnlockAchievement(id);
}

// Send a message to `player`'s own player object, on that player's machine.
function MPAch::SendToPlayer(player, msg, data)
{
	MPAch.Log(MPAch.Role() + ": -> " + MPAch.PlayerLabel(player) + " " + msg + " '" + data + "'");
	Networking.SendToProxy(player, player, msg, data);
}

function MPAch::ForEachOtherPlayer(fn)
{
	local me = MPAch.LocalPlayer();
	local p = Networking.FirstPlayer();
	local guard = 0;
	while (p && guard < 16) {
		if (p != me) fn(p);
		p = Networking.NextPlayer();
		guard++;
	}
}

function MPAch::ShareWithOthers(id)
{
	MPAch.ForEachOtherPlayer(function(p) {
		MPAch.SendToPlayer(p, "MPAchUnlock", id);
	});
}

// Raises an event on every machine (including this one); each one decides for its own player.
function MPAch::BroadcastEvent(kind)
{
	// Deferred by a frame, so the trigger's other scripts (e.g. ChooseService) run first.
	if (ND.g_PlayerCore.m_player) {
		ND.g_PlayerCore.PostMessage(MPAch.LocalPlayer(), "MPAchEvent", kind);
	} else {
		MPAch.EvaluateEvent(kind, MPAch.LocalPlayer());
	}
	MPAch.ForEachOtherPlayer(function(p) {
		MPAch.SendToPlayer(p, "MPAchEvent", kind);
	});
}

//------------------------------------------------------------------------------------------------------------
//  Social.UnlockAchievement wrapper (catches every Squirrel-side unlock, e.g. achievements.nut)
//------------------------------------------------------------------------------------------------------------
function MPAch::OnScriptUnlock(id)
{
	if (!MPAch.IsMP()) {
		return ::MPAch_RealSocial.UnlockAchievement(id);
	}

	MPAch.Log(MPAch.Role() + ": script asked for " + id);

	foreach (svc, name in MPAch.CAREER_BY_SERVICE) {
		if (name == id) {
			// Fired by whoever walked through a career door; each player gets their own branch.
			MPAch.BroadcastEvent("career");
			return true;
		}
	}
	foreach (svc, name in MPAch.FINISH_BY_SERVICE) {
		if (name == id) {
			MPAch.BroadcastEvent("finish");
			return true;
		}
	}

	local r = MPAch.RealUnlock(id, "script");
	if (id in MPAch.SHARED) {
		MPAch.ShareWithOthers(id);
	}
	return r;
}

// The script VM may survive a level change, in which case Social is already our wrapper.
try {
	if (!((typeof ::Social == "table") && ("MPAchWrapper" in ::Social))) {
		::MPAch_RealSocial <- ::Social;
		::Social <- {
			MPAchWrapper = true,
			UnlockAchievement = function(id) { return ::MPAch.OnScriptUnlock(id); }
		};
		MPAch.Log("Social.UnlockAchievement wrapped");
	}
} catch (e) {
	// Story achievements then only unlock on the machine that runs the trigger (usually the host).
	::MPAch_RealSocial <- Social;
	MPAch.Log("could not wrap Social.UnlockAchievement: " + e);
}

//------------------------------------------------------------------------------------------------------------
//  Per-player events (career / finish)
//------------------------------------------------------------------------------------------------------------
function MPAch::EvaluateEvent(kind, me)
{
	local svc = null;
	if (Property.PossessedSimple(me, "Service")) {
		svc = Property.Get(me, "Service");
	}

	if (kind == "career") {
		// Only trust a Service that was actually set on this player (not an archetype default).
		if (svc == null || svc < 0 || svc > 2) {
			MPAch.Log(MPAch.Role() + ": career event, but no Service set on " + me + " yet (" + svc + ")");
			return;
		}
		MPAch.RealUnlock(MPAch.CAREER_BY_SERVICE[svc], "career event, Service=" + svc);
	} else if (kind == "finish") {
		if (svc == null) svc = Property.Get(me, "Service");
		if (svc == null || svc < 0 || svc > 2) {
			MPAch.Log(MPAch.Role() + ": finish event, unknown Service " + svc);
			return;
		}
		MPAch.RealUnlock(MPAch.FINISH_BY_SERVICE[svc], "finish event, Service=" + svc);
	}
}

function MPAch::CheckArchivist(why)
{
	if (MPAch.m_archivistDone || !MPAch.IsMP()) return;
	local count = Quest.Get("AudioLogCount");
	if (count >= MPAch.ARCHIVIST_LOGS) {
		MPAch.m_archivistDone = true;
		MPAch.RealUnlock("SS2R_ARCHIVIST", why + ", AudioLogCount=" + count);
	}
}

//------------------------------------------------------------------------------------------------------------
//  Kills
//------------------------------------------------------------------------------------------------------------

// Same chain as Nightdive's allobjs handler, which asks for the SOURCE of a CulpableFor / CurWeapon /
// ~Firer link pointing at the culprit; otherwise the culprit itself. Done here with the reversed
// flavors from the culprit. (ObjID, LinkDest and PostMessage only exist inside script classes, so
// this file uses Object.Named, sLink and PlayerCore.PostMessage.)
function MPAch::ResolveKiller(culprit)
{
	foreach (flavor in ["~CulpableFor", "~CurWeapon", "Firer"]) {
		local l = Link.GetOne(flavor, culprit, 0);
		if (l) {
			return sLink(l).To();
		}
	}
	return culprit;
}

function MPAch::OnVictimSlain(victim, culprit, kind)
{
	if (!culprit || culprit == victim) return;

	local killer = MPAch.ResolveKiller(culprit);
	local me = MPAch.LocalPlayer();

	if (Networking.IsPlayer(killer)) {
		local t = [];
		if (kind == Object.Named("Armor Piercing Impact") && Object.InheritsFrom(victim, "Robots")) {
			t.push("SS2R_RIGHT_TOOL_FOR_THE_JOB");
		}
		if (Object.HasMetaProperty(victim, "Frozen")) {
			t.push("SS2R_STUNNING");
		}
		t.push("?SS2R_YOU_CANT_SEE_ME");

		local arch = Object.Archetype(culprit);
		if (arch == Object.Named("Electro Shock")) {             // laser rapier
			t.push("SS2R_CHOP_SUEY");
		} else if (arch == Object.Named("Big Fusion Explosion")) {   // fusion cannon death mode
			t.push("?SS2R_OVERKILL");
		} else if (arch == Object.Named("AH Annelid Launcher Explosion") ||
		           arch == Object.Named("AA Annelid Launcher Explosion")) {
			t.push("SS2R_FIRE_AND_FORGET");
		}

		if (killer == me) {
			// Nightdive's handler normally covers this machine's own player; repeating the checks
			// here costs nothing (a second unlock is ignored) and does not depend on it.
			MPAch.HandleKillTokens(MPAch.Join(t, ","), me);
		} else {
			MPAch.Log(MPAch.Role() + ": " + victim + " slain by " + MPAch.PlayerLabel(killer) +
				" (culprit " + culprit + ", kind " + kind + ")");
			MPAch.SendToPlayer(killer, "MPAchKill", MPAch.Join(t, ","));
		}
	} else if (Object.HasMetaProperty(killer, "Charmed")) {
		// allobjs gives Strange Bedfellows to this machine's player whatever the charmer; the charmer
		// cannot be recovered here, so the whole session gets it.
		MPAch.Log(MPAch.Role() + ": charmed " + killer + " killed " + victim);
		MPAch.ShareWithOthers("SS2R_STRANGE_BEDFELLOWS");
	}
}

function MPAch::KillerSideCheck(id, me)
{
	if (id == "SS2R_YOU_CANT_SEE_ME") {
		try {
			return ShockPsi.IsInvisibleWithGracePeriod(MPAch.INVISIBLE_GRACE_MS) ? true : false;
		} catch (e) {
			MPAch.Log("ShockPsi.IsInvisibleWithGracePeriod failed: " + e);
			return false;
		}
	}
	if (id == "SS2R_OVERKILL") {
		local guns = [];
		try { local g = ShockGame.Equipped(0); if (g) guns.push(g); } catch (e) {}
		foreach (l in Link.GetAll("Contains", me)) {
			guns.push(sLink(l).To());
		}
		foreach (g in guns) {
			if (Object.InheritsFrom(g, "Fusion Cannon") &&
				Property.Get(g, "GunState", "Modification") >= 2) {
				return true;
			}
		}
		return false;
	}
	return false;
}

function MPAch::HandleKillTokens(data, me)
{
	foreach (tok in MPAch.Split("" + data, ",")) {
		if (tok[0] == '?') {
			local id = tok.slice(1);
			if (MPAch.KillerSideCheck(id, me)) {
				MPAch.RealUnlock(id, "kill relayed from host, checked here");
			}
		} else {
			MPAch.RealUnlock(tok, "kill relayed from host");
		}
	}
}

//------------------------------------------------------------------------------------------------------------
//  Scripts
//------------------------------------------------------------------------------------------------------------

// Messages for this machine's own player object. Nightdive's NDPlayer script (which holds the last free
// script slot on "The Player") forwards every message on the local player object to PlayerCore
// listeners, so this is a PlayerCore handler rather than a script of its own.
class ND.MPAchHandler {
	m_name = "MPAchHandler";
	m_subscribed = false;
	m_timer = 0.0;

	function Init()
	{
		if (m_subscribed) return;
		m_subscribed = true;
		// An error here would stop PlayerCore from initialising the handlers after this one.
		try {
			ND.g_PlayerCore.Subscribe(this, "MPAchUnlock");
			ND.g_PlayerCore.Subscribe(this, "MPAchKill");
			ND.g_PlayerCore.Subscribe(this, "MPAchEvent");
			MPAch.Log(MPAch.Role() + ": handler ready, player " + MPAch.LocalPlayer());
		} catch (e) {
			MPAch.Log("handler init failed: " + e);
		}
	}

	// Archivist: look at the shared audio log counter every few seconds.
	function OnFrameUpdate(deltaTime)
	{
		m_timer += deltaTime;
		if (m_timer < 5.0) return;
		m_timer = 0.0;
		try {
			MPAch.CheckArchivist("audio log count");
		} catch (e) {
		}
	}

	function OnMPAchUnlock(m)
	{
		MPAch.RealUnlock("" + m.data, "relayed");
	}

	function OnMPAchKill(m)
	{
		MPAch.HandleKillTokens(m.data, MPAch.LocalPlayer());
	}

	function OnMPAchEvent(m)
	{
		MPAch.EvaluateEvent("" + m.data, MPAch.LocalPlayer());
	}
}

// On every monster. Credits kills made by remote players.
class MPAchVictim extends SqRootScript
{
	function OnSlain()
	{
		if (!Networking.IsMultiplayer()) return;
		if (!Networking.HostedHere(self)) return;
		local m = message();
		try {
			MPAch.OnVictimSlain(self, m.culprit, m.kind);
		} catch (e) {
			MPAch.Log("kill check failed for " + self + ": " + e);
		}
	}
}

ND.g_PlayerCore.AddHandler(ND.MPAchHandler());

// Last free script slot on Monsters (robots and turrets included). No new archetypes are created,
// so object IDs in existing saves are not shifted.
ND.Archetype("Monsters", function(){
	AddScript("MPAchVictim");
});

MPAch.Log("ready");
