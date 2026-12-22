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
//    * Manual backfill: `set mpach_backfill 1` in the console unlocks what the player's own character
//      and the campaign's progress already prove. It never runs automatically.
//
//  Needs Nightdive's own "System Shock 2: 25th Anniversary Remaster" mod enabled (it provides the ND
//  script library this file builds on).
//
//  Nothing here does anything in single player.
//  All decisions are printed to kexengine.log with the prefix [MPAch].
//
//============================================================================================================

print("[MPAch] mp_achievements.nut 0.0.5-dev3 loading");

// Nightdive's ND script library must exist before this file can run. The game loads the mods at the
// end of the Mods menu's list first, so this file can run before the library does. In that case the
// rest of the file waits, and runs as soon as the library has made its player core (ND.g_PlayerCore).
if (!("NDLate" in getroottable())) ::NDLate <- { queue = [], armed = false };
if (!("Wait" in ::NDLate)) ::NDLate.Wait <- function(tag, body)
{
	local root = getroottable();
	if (("ND" in root) && (typeof root.ND == "table") && ("g_PlayerCore" in root.ND)) {
		body.call(root);
		return;
	}
	print("[" + tag + "] waiting for Nightdive's ND script library to load");
	::NDLate.queue.push(function() {
		print("[" + tag + "] ND script library loaded - starting");
		body.call(getroottable());
	});
	if (::NDLate.armed) return;
	::NDLate.armed = true;
	local run = function() {
		::NDLate.armed = false;
		local q = ::NDLate.queue;
		::NDLate.queue = [];
		foreach (f in q) { try { f(); } catch (e) { print("[NDLate] a waiting script failed: " + e); } }
	};
	// Hooks the creation of a new slot in table t; done(key, value) returns true to unhook.
	local watch = function(t, done) {
		local prev = t.getdelegate();
		local d = {
			_newslot = function(k, v) {
				t.rawset(k, v);
				if (done(k, v)) t.setdelegate(prev);
			}
		};
		if (prev) d.setdelegate(prev);
		t.setdelegate(d);
	};
	local onND = function(nd) {
		watch(nd, function(k, v) { if (k != "g_PlayerCore") return false; run(); return true; });
	};
	if (("ND" in root) && (typeof root.ND == "table")) onND(root.ND);
	else watch(root, function(k, v) { if (k != "ND" || typeof v != "table") return false; onND(v); return true; });
};

::NDLate.Wait("MPAch", function() {

	::MPAch <- {
		VERSION = "0.0.5-dev3",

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

		// Manual backfill (console: set mpach_backfill 1).
		BACKFILL_CONFIG = "mpach_backfill",

		// Story achievements the campaign must have passed to be on a given deck. Stage numbers come
		// from MPAch.Stage(). Only steps the game cannot be progressed without.
		STORY_BY_STAGE = [
			[2, "SS2R_WELCOME_ABOARD_SOLDIER"],   // left Cryo Recovery B (on MedSci 2 or later)
			[4, "SS2R_INTO_THE_GUTS"],            // went through Engineering
			[4, "SS2R_HARD_REBOOT"],              // engine core restarted, lifts to Hydroponics work
			[5, "SS2R_ANTITOXIN"],                // lift shaft cleared, Operations reachable
			[6, "SS2R_BACKDOOR_ATTACK"],          // sim units reprogrammed, Recreation reachable
			[7, "SS2R_PRIM_DATA_LOOP_COMP"],      // transmission sent, Command reachable
			[10, "SS2R_MIND_BLOWING"],            // brain of the Many destroyed, SHODAN level
		],

		// Level 6 achievements, in the order the engine checks them.
		LEVEL6 = [
			["BaseWeaponDesc", "Conventional", "SS2R_LOCK_AND_LOAD"],
			["BaseWeaponDesc", "Energy", "SS2R_POWERED_UP"],
			["BaseWeaponDesc", "Heavy", "SS2R_BIGGER_IS_BETTER"],
			["BaseWeaponDesc", "Annelid", "SS2R_HOW_EXTRAORDINARY"],
			["BaseTechDesc", "Hack", "SS2R_LOOK_AT_YOU_HACKER"],
			["BaseTechDesc", "Repair", "SS2R_MISTER_FIX_IT"],
			["BaseTechDesc", "Modify", "SS2R_CUSTOM_FIRMWARE"],
			["BaseTechDesc", "Maintain", "SS2R_I_LOOK_AFTER_MY_THINGS"],
			["BaseTechDesc", "Research", "SS2R_WHERES_MY_MICROSCOPE"],
			["BaseStatsDesc", "STR", "SS2R_STRONGMAN"],
			["BaseStatsDesc", "END", "SS2R_I_CAN_TAKE_IT"],
			["BaseStatsDesc", "PSI", "SS2R_FREE_YOUR_MIND"],
			["BaseStatsDesc", "AGI", "SS2R_QUICKSILVER"],
			["BaseStatsDesc", "CYB", "SS2R_CYBERPUNK"],
		],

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
			// The game's own check (achievements.nut) needs Difficulty 4, and co-op always runs on 5.
			// Custom Difficulty records "CDiffImpossible" = 1 when the host started this session on
			// Impossible or Impossible (Custom) with "Stay dead until revived"; the settings can't change
			// during a co-op game, so that covers the whole run.
			local imp = 0;
			try { if (Quest.Exists("CDiffImpossible")) imp = Quest.Get("CDiffImpossible"); } catch (e) {}
			if (imp == 1) MPAch.RealUnlock("SS2R_DEUS_EX_MACHINA", "finish event, session counts as Impossible (Custom Difficulty)");
			else MPAch.Log(MPAch.Role() + ": finish event, session does not count as Impossible - no Deus Ex Machina");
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
	//  Manual backfill
	//
	//  Never runs by itself. A player types `set mpach_backfill 1` in the console during a co-op session;
	//  that player's machine then works out which achievements the state of their own character and of
	//  the campaign already proves, and unlocks them. Unlocking something already unlocked does nothing.
	//
	//  Kills, hacks, psi use and other one-off actions leave no trace in the game state, so they cannot
	//  be backfilled.
	//------------------------------------------------------------------------------------------------------------

	// How far the campaign has come, from the map being played. Decks are only reachable in this order.
	function MPAch::Stage()
	{
		local m = ND.GetMapName();
		if (m == "medsci1") return 1;
		if (m == "medsci2") return 2;
		if (m == "eng1") return 3;          // the "Into the guts" trigger is at this map's entrance
		if (m == "eng2") return 4;
		if (m.find("hydro") == 0) return 4;
		if (m.find("ops") == 0) return 5;
		if (m.find("rec") == 0) return 6;
		if (m.find("command") == 0) return 7;
		if (m.find("rick") == 0) return 8;
		if (m == "many") return 9;
		if (m == "shodan") return 10;
		return 0;                           // earth, station, anything unknown
	}

	// Returns the list of achievement ids that qualified.
	function MPAch::Backfill()
	{
		local got = [];
		local me = MPAch.LocalPlayer();
		if (!me) return got;
		local stage = MPAch.Stage();
		MPAch.Log(MPAch.Role() + ": manual backfill, map " + ND.GetMapName() + ", stage " + stage);

		local grant = function(id, why) {
			got.push(id);
			MPAch.RealUnlock(id, "backfill: " + why);
		};

		// --- this player's own character ---
		if (stage >= 1 && Property.PossessedSimple(me, "Service")) {
			local svc = Property.Get(me, "Service");
			if (typeof svc == "integer" && svc >= 0 && svc <= 2) {
				grant(MPAch.CAREER_BY_SERVICE[svc], "Service=" + svc);
			}
		}
		foreach (row in MPAch.LEVEL6) {
			if (Property.Possessed(me, row[0])) {
				local v = Property.Get(me, row[0], row[1]);
				if (typeof v == "integer" && v >= 6) {
					grant(row[2], row[1] + " is " + v);
				}
			}
		}
		if (Property.Possessed(me, "TraitsDesc")) {
			local all = true;
			for (local i = 1; i <= 4; i++) {
				local t = Property.Get(me, "TraitsDesc", "Trait " + i);
				if (typeof t != "integer" || t == 0) all = false;
			}
			if (all) grant("SS2R_SERVICE_PACK", "4 OS upgrades");
		}

		// --- the shared campaign ---
		foreach (row in MPAch.STORY_BY_STAGE) {
			if (stage >= row[0]) grant(row[1], "campaign is at stage " + stage);
		}
		if (Quest.Get("SimLoveCount") >= 4) grant("SS2R_IM_A_LOVER", "SimLoveCount");
		if (Quest.Get("AudioLogCount") >= MPAch.ARCHIVIST_LOGS) grant("SS2R_ARCHIVIST", "AudioLogCount");

		return got;
	}

	function MPAch::OnBackfillCommand()
	{
		local text;
		if (!MPAch.IsMP()) {
			text = "Co-op Achievements: backfill only works in a co-op session.";
		} else {
			try {
				local got = MPAch.Backfill();
				text = "Co-op Achievements: backfill done, " + got.len() + " achievement(s) qualify.";
			} catch (e) {
				MPAch.Log("backfill failed: " + e);
				text = "Co-op Achievements: backfill failed, see kexengine.log.";
			}
		}
		MPAch.Log(text);
		try {
			ND.g_PlayerCore.PlayerMessage(text, 6000);
		} catch (e) {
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
				// PlayerCore polls this config value every frame and calls OnConfigChange when it changes.
				ND.g_PlayerCore.ConfigSubscribe(this, MPAch.BACKFILL_CONFIG);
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

		// Console: set mpach_backfill 1
		function OnConfigChange(config, value)
		{
			if (config != MPAch.BACKFILL_CONFIG || value == 0) return;
			// Back to 0 first, so the command can be used again and a failure below cannot repeat it.
			Debug.Command("set", MPAch.BACKFILL_CONFIG + " 0");
			MPAch.OnBackfillCommand();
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
});
