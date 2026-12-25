//============================================================================================================
//
//  Custom Difficulty - script part  (custom_difficulty.nut)
//
//  Two jobs.
//
//  1. Autosaves, Iron Man and Hardcore (single player and co-op). Once a second this script tells the DLL whether
//     the player is alive and has been out of danger for a while. The DLL keeps the clock and asks the
//     game for an autosave when both are true and something happened since the last one: a fight, an
//     objective, or a change of the player's inventory, whichever the player ticked in the menu. There is no timer. In co-op only the host's game saves.
//     Hardcore in co-op: when the whole team is dead the host's DLL deletes the session's saves and the
//     game ends for everyone (see GameOver below). Hardcore in single player is handled by the DLL alone.
//
//  2. The co-op option "Stay dead until revived". The native part (custom_difficulty.dll) holds back
//     the game's own respawn; this script decides when to let it through and lets the dead player
//     watch the rest of the team meanwhile.
//
//  Rules of "stay dead":
//    * A player who dies on a deck with an active reconstruction machine (and can pay, if it costs)
//      is rebuilt as usual. That part never reaches this script.
//    * Otherwise the player stays dead and spectates a living teammate in third person: the mouse
//      turns the view, left / right click (or Space) switch teammate, and the teammate's health,
//      psi, nanites and ammo are shown.
//    * When the deck's machine becomes active, dead players are rebuilt there, each paying their own
//      cost. A dead player who cannot pay can press R to pay with the nanites of the teammate they
//      are watching.
//    * When the team moves to another deck, dead players are rebuilt there if that deck's machine is
//      active (same rules), and keep spectating if it is not.
//    * When nobody is left alive, the host loads the session's newest save; if that fails the game
//      ends for everyone.
//    * A player who was dead when the game was saved is dead again after loading.
//    * The host can type `set cd_revive 1` in the console to respawn every dead player (a way out
//      if something goes wrong).
//
//  Talks to the DLL through Quest.Get("CDX_<call>"). Those calls are answered locally by the DLL;
//  nothing is stored in the save or sent over the network. Without the DLL they return 0 and this
//  script does nothing.
//
//  Needs Nightdive's own "System Shock 2: 25th Anniversary Remaster" mod enabled (it provides the ND
//  script library this file builds on). Everything is logged to kexengine.log with the prefix [CDiff].
//
//============================================================================================================

print("[CDiff] custom_difficulty.nut 0.0.5-dev6 loading");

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

::NDLate.Wait("CDiff", function() {

	// The file can be present twice (enabled as a mod and installed as an always-on script).
	if ("CDiff" in getroottable()) {
		print("[CDiff] already loaded - skipping the second copy");
		return;
	}

	::CDiff <- {
		REVIVE_CONFIG = "cd_revive",   // console: set cd_revive 1 (host)
		KEY_PAY_NAME = "R",            // be reconstructed with the watched teammate's nanites
	};

	function CDiff::Log(text)
	{
		print("[CDiff] " + text);
	}

	// Local call into custom_difficulty.dll. 0 when the DLL is not there.
	function CDiff::Dll(call)
	{
		try {
			return Quest.Get("CDX_" + call);
		} catch (e) {
			return 0;
		}
	}

	function CDiff::Me()
	{
		return Networking.PlayerNumToObj(Networking.MyPlayerNum());
	}

	function CDiff::Num(obj)
	{
		return Networking.ObjToPlayerNum(obj);
	}

	function CDiff::Name(obj)
	{
		try {
			local n = "" + Networking.GetPlayerName(obj);
			if (n.len() > 0) return n;
		} catch (e) {
		}
		return "Player " + CDiff.Num(obj);
	}

	// Calls fn(playerObject) for every player in the session except this machine's.
	function CDiff::ForEachOther(fn)
	{
		local me = CDiff.Me();
		local list = [];
		local p = Networking.FirstPlayer();
		local guard = 0;
		while (p && guard < 16) {
			if (p != me) list.push(p);
			p = Networking.NextPlayer();
			guard++;
		}
		foreach (o in list) fn(o);
	}

	// Sends a message to `player`'s own player object, on that player's machine.
	function CDiff::Send(player, msg, data)
	{
		CDiff.Log("-> p" + CDiff.Num(player) + " " + msg + " " + data);
		Networking.SendToProxy(player, player, msg, data);
	}

	function CDiff::SendAll(msg, data)
	{
		CDiff.ForEachOther(function(p) {
			CDiff.Send(p, msg, data);
		});
	}

	function CDiff::Say(text, time = 6000)
	{
		try {
			ShockGame.AddText(text, CDiff.Me(), time);
		} catch (e) {
		}
	}

	// Player number carried by a message, or null.
	function CDiff::ToNum(data)
	{
		try {
			return data.tointeger();
		} catch (e) {
			return null;
		}
	}

	// The host keeps "player N is dead" in the campaign's saved values, so a save made while someone is
	// dead brings them back dead. (The game itself saves such a player as alive.)
	function CDiff::MarkDead(n, dead)
	{
		if (!CDiff.Dll("host")) return;
		try {
			local name = "CDDeadP" + n;
			local now = 0;
			try { now = Quest.Get(name); } catch (e) {}
			if ((now ? 1 : 0) == (dead ? 1 : 0)) return;
			Quest.Set(name, dead ? 1 : 0, eQuestDataType.kQuestDataCampaign);
			CDiff.Log("saved state: player " + n + (dead ? " is dead" : " is alive"));
		} catch (e) {
			CDiff.Log("could not record player " + n + " as " + (dead ? "dead" : "alive") + ": " + e);
		}
	}

	function CDiff::MapName()
	{
		try {
			local m = string();
			Version.GetMap(m);
			return m.tostring().tolower();
		} catch (e) {
			return "";
		}
	}

	//------------------------------------------------------------------------------------------------------------
	//  Handler on this machine's own player (see mp_achievements.nut for why this is a PlayerCore handler)
	//------------------------------------------------------------------------------------------------------------
	class ND.CDiffHandler {
		m_name = "CDiffHandler";
		m_subscribed = false;

		m_dead = false;        // this machine's player is held dead
		m_target = 0;          // teammate being watched
		m_cam = 0;             // camera object that follows the watched teammate
		m_camPos = null;       // where the camera is now (smoothed)
		m_orbitYaw = 0.0;      // mouse: degrees around the teammate (0 = behind them)
		m_orbitPitch = 14.0;   // mouse: degrees above the teammate
		m_camFace = null;      // the camera's facing as the engine reported it after we set it
		m_mouseMode = -1;      // 1 cursor position drives the orbit, 0 mouse-look does
		m_meFace = null;       // set once the first frame of mouse movement has been discarded
		m_mouseSeen = 0;       // pixels of mouse movement received (diagnostics)
		m_stats = null;        // player number -> what that player last reported about themselves
		m_statTick = 0.0;
		m_nanTick = 0.0;
		m_nanLast = -1;
		m_askWait = 0.0;       // seconds until the teammate may be asked to pay again
		m_keys = 0;            // buttons and keys held last frame (from the DLL)
		m_mapWait = 1.5;       // seconds after a load or deck change before the machine state is trusted
		m_reholdTick = 1.0;
		m_sinceLoad = 0.0;     // seconds this copy of the script has been running in a game
		m_reslain = false;     // already put back to death after a load
		m_aliveTick = 0.0;     // living players repeat "I am alive" so a lost message cannot leave them marked dead
		m_paidFor = null;      // player number -> true: I already paid this player's reconstruction
		m_seen = null;         // message name -> true once its first arrival has been logged
		m_diag = 0.0;          // seconds of camera diagnostics still to log
		m_diagTick = 0.0;
		m_deadPlayers = null;  // player number -> true, for the other players
		m_unpaid = null;       // player number -> true: dead, machine active, cannot pay
		m_paidForMe = false;   // a teammate paid my reconstruction
		m_toldUnpaid = false;
		m_map = null;
		m_tick = 0.0;          // slow checks
		m_announce = 0.0;      // repeat "I am dead" for late joiners
		m_releaseWait = -1.0;  // seconds since a respawn was requested
		m_releaseKind = 0;
		m_allDead = -1.0;      // seconds since nobody was alive
		m_over = false;
		m_overWait = 0.0;
		m_overLoad = false;
		m_overHard = false;    // Hardcore: the game ends instead of loading the last save
		m_ironTick = 0.0;      // seconds since the last report to the DLL
		m_ironHp = -1;         // health last frame
		m_ironCalm = 0.0;      // seconds since the last fight or health loss (starts again on every map)
		m_ironFightTick = 0.0; // the fight check runs four times a second
		m_ironInFight = false; // an enemy was attacking a player at the last check
		m_ironErr = false;     // a failure of the report was logged
		m_ironHurt = false;    // there was a fight (or health was lost) since the last report
		m_ironInv = null;      // what the player carried at the last report
		m_diffTick = 0.0;      // co-op: seconds since the last look at the host's difficulty changes
		m_diffChg = null;      // how many changes there were at the last look

		function Init()
		{
			if (m_subscribed) return;
			m_subscribed = true;
			m_deadPlayers = {};
			m_unpaid = {};
			m_paidFor = {};
			m_seen = {};
			// An error here would stop PlayerCore from initialising the handlers after this one.
			try {
				ND.g_PlayerCore.Subscribe(this, "CDDead");
				ND.g_PlayerCore.Subscribe(this, "CDAlive");
				ND.g_PlayerCore.Subscribe(this, "CDUnpaid");
				ND.g_PlayerCore.Subscribe(this, "CDPaid");
				ND.g_PlayerCore.Subscribe(this, "CDReviveAll");
				ND.g_PlayerCore.Subscribe(this, "CDPayFor");
				ND.g_PlayerCore.Subscribe(this, "CDStatA");
				ND.g_PlayerCore.Subscribe(this, "CDStatB");
				ND.g_PlayerCore.Subscribe(this, "CDStatC");
				ND.g_PlayerCore.ConfigSubscribe(this, CDiff.REVIVE_CONFIG);
				CDiff.Log("handler ready");
			} catch (e) {
				CDiff.Log("handler init failed: " + e);
			}
		}

		function OnFrameUpdate(deltaTime)
		{
			try {
				Update(deltaTime);
			} catch (e) {
				CDiff.Log("update failed: " + e);
			}
		}

		// Is an enemy fighting a player right now? The engine keeps an "AIAttack" link from every creature,
		// turret or robot to the thing it is attacking. In co-op the host checks every player, since only
		// the host's game saves. false also when the link kind cannot be read (logged once).
		function InFight(me)
		{
			try {
				local kind = LinkTools.LinkKindNamed("AIAttack");
				if (Link.AnyExist(kind, 0, me)) return true;
				if (Networking.IsMultiplayer()) {
					local p = Networking.FirstPlayer();
					local guard = 0;
					while (p && guard < 16) {
						if (p != me && Link.AnyExist(kind, 0, p)) return true;
						p = Networking.NextPlayer();
						guard++;
					}
				}
			} catch (e) {
				if (!("aiattack" in m_seen)) {
					m_seen["aiattack"] <- true;
					CDiff.Log("could not read the AIAttack links (" + e + ") - fights are judged by health loss only");
				}
			}
			return false;
		}

		// Autosaves: report this player's state to the DLL once a second. The DLL decides when
		// an autosave is due; it only asks for one while the player is alive, out of a fight (no enemy
		// has been attacking a player, and no health was lost, for 10 seconds), and not on one of the two
		// training maps.
		function IronUpdate(dt)
		{
			local step = (dt > 0.1) ? 0.1 : dt;
			local me = 0;
			try { me = ND.g_PlayerCore.GetPlayer(); } catch (e) {}
			if (!me) return;
			local hp = 0;
			try { hp = Property.Get(me, "HitPoints"); } catch (e) {}
			// Health loss still counts: it also covers radiation, toxins and falls.
			local fight = false;
			if (m_ironHp >= 0 && hp < m_ironHp) fight = true;
			m_ironFightTick += step;
			if (m_ironFightTick >= 0.25) {
				m_ironFightTick = 0.0;
				m_ironInFight = InFight(me);
				if (m_ironInFight && !("fight" in m_seen)) {
					m_seen["fight"] <- true;
					CDiff.Log("first fight seen through the AIAttack links");
				}
			}
			if (m_ironInFight) fight = true;
			if (fight) { m_ironCalm = 0.0; m_ironHurt = true; }
			else m_ironCalm += step;
			m_ironHp = hp;
			m_ironTick += step;
			if (m_ironTick < 1.0) return;
			m_ironTick = 0.0;
			local bits = 0;
			if (hp > 0 && !m_dead && !m_over) bits = bits | 1;
			if (m_ironCalm >= 10.0) bits = bits | 2;
			local map = CDiff.MapName();
			if (map.find("earth") == null && map.find("station") == null) bits = bits | 4;
			if (m_ironHurt) bits = bits | 8;
			m_ironHurt = false;
			// Spent something (nanites or cyber modules went down), or picked up or used something?
			local inv = InventoryMark(me);
			if (inv != null) {
				if (m_ironInv != null) {
					local spent = inv.nanites < m_ironInv.nanites || inv.modules < m_ironInv.modules;
					if (spent) bits = bits | 32;
					if (inv.items != m_ironInv.items || inv.nanites > m_ironInv.nanites
						|| inv.modules > m_ironInv.modules) bits = bits | 16;
				}
				m_ironInv = inv;
			}
			CDiff.Dll("ironme_" + me);   // lets the DLL ask the game whether this player is dying
			local r = CDiff.Dll("ironst_" + bits);
			if (r & 1) {
				local what = (CDiff.Dll("iron") == 2) ? "Hardcore" : "Iron Man";
				try { ShockGame.AddText(what + ": you cannot save. The game autosaves for you.", me, 6000); } catch (e) {}
			}
		}

		// Co-op: the host can change the difficulty during the game. The DLL writes it into the campaign
		// variables, which the engine sends to everyone; this tells the player, and makes this machine
		// use the new values now instead of whenever the game next reads its difficulty.
		function DiffUpdate(dt)
		{
			m_diffTick += (dt > 0.1) ? 0.1 : dt;
			if (m_diffTick < 1.0) return;
			m_diffTick = 0.0;
			if (CDiff.Dll("host")) CDiff.Dll("deadn_" + (m_deadPlayers.len() + (m_dead ? 1 : 0)));
			local chg = CDiff.Dll("diffchg");
			// Right after joining or loading the count is still arriving: that is not a change.
			if (m_diffChg != null && chg > m_diffChg && m_sinceLoad >= 12.0) {
				Quest.Get("Difficulty");
				local c = CDiff.Dll("diffcode");
				local names = ["Custom", "Easy", "Normal", "Hard", "Impossible", "Multiplayer"];
				local text = (c >= 10) ? names[c - 10] + " (Custom)" : names[c];
				CDiff.Log("the host changed the difficulty to " + text);
				CDiff.Say("The host changed the difficulty: " + text);
			}
			m_diffChg = chg;
		}

		// What the player carries: nanites, cyber modules, and one number that changes whenever the
		// other items or how many of them do. null if it cannot be read.
		function InventoryMark(me)
		{
			try {
				local r = {items = 0, nanites = 0, modules = 0};
				foreach (l in Link.GetAll(LinkTools.LinkKindNamed("Contains"), me, 0)) {
					local it = sLink(l).To();
					local n = 1;
					try { n = Property.Get(it, "StackCount").tointeger(); } catch (e) {}
					local name = "";
					try { name = ShockGame.GetArchetypeName(it).tolower(); } catch (e) {}
					if (name.find("nanite") != null) r.nanites += n;
					else if (name.find("fakecookie") != null || name.find("fake cookie") != null) r.modules += n;
					else r.items = (r.items * 31 + it * 7 + n) & 0x3fffffff;
				}
				return r;
			} catch (e) {
				return null;
			}
		}

		function Update(dt)
		{
			if (m_deadPlayers == null) return;   // Init has not run yet
			try { IronUpdate(dt); } catch (e) {
				if (!m_ironErr) CDiff.Log("iron update failed: " + e);
				m_ironErr = true;
			}
			if (!Networking.IsMultiplayer()) return;
			if (!CDiff.Dll("ping")) return;   // no DLL, nothing to do
			if (m_over) { OverUpdate(dt); return; }
			DiffUpdate(dt);

			// A new deck. Dead players stay dead: they are rebuilt only if this deck's reconstruction
			// machine is active (CheckRevive), otherwise they keep spectating. The other players' state
			// is asked for again (the dead repeat "I am dead" every few seconds), the camera object did
			// not come along, and the deck's own start-up gets a few seconds to set its machine state.
			local map = CDiff.MapName();
			if (m_map == null) m_map = map;
			if (map != m_map) {
				CDiff.Log("new map " + map + (m_dead ? " - still dead, waiting for this deck's machine" : ""));
				m_map = map;
				m_deadPlayers = {};
				m_unpaid = {};
				m_paidFor = {};
				m_toldUnpaid = false;
				m_paidForMe = false;
				m_target = 0;
				m_cam = 0;
				m_camPos = null;
				m_announce = 5.0;
				m_mapWait = 1.5;
			}
			if (m_mapWait > 0.0) m_mapWait -= (dt > 0.1) ? 0.1 : dt;

			local holding = CDiff.Dll("holding");
			// The game loads a fresh copy of its scripts (and of this one) for every deck. If our player
			// was held dead when that happened, the DLL lost its grip: ask the game to finish dying
			// again, which the DLL catches and holds as before. Only for a player who really is dead.
			// Also checked for a few seconds after any load, for a save that was made while dead and is
			// loaded after the game was restarted.
			NaniteWatch(dt);
			if (m_sinceLoad < 12.0) {
				local before = m_sinceLoad;
				// The first frames after a load report a huge time step: count them as short ones.
				m_sinceLoad += (dt > 0.1) ? 0.1 : dt;
				if (before <= 3.0 && m_sinceLoad > 3.0) {
					local me0 = CDiff.Me();
					local hp0 = "?";
					try { hp0 = Property.Get(me0, "HitPoints"); } catch (e) {}
					CDiff.Log("after load: player " + me0 + " health " + hp0 + " dying " + CDiff.Dll("dying_" + me0)
						+ " mode " + CDiff.Dll("mode") + " holding " + holding + " rehold " + CDiff.Dll("rehold"));
				}
			}
			if (!holding && !m_dead && (CDiff.Dll("rehold") || (m_sinceLoad < 12.0 && CDiff.Dll("mode")))) {
				m_reholdTick += (dt > 0.1) ? 0.1 : dt;
				if (m_reholdTick > 0.2) {   // starts above this, so the very first frame checks
					m_reholdTick = 0.0;
					local hp = 1;
					local me = CDiff.Me();
					try { hp = Property.Get(me, "HitPoints"); } catch (e) {}
					local dying = CDiff.Dll("dying_" + me);
					if (hp <= 0 || dying) {
						CDiff.Log("still dead after a load (health " + hp + ", dying " + dying + ") - taking the hold again");
						try {
							local ps = ND.g_PlayerCore.m_player;
							if (ps) ps.SetOneShotTimer.call(ps, "FinishDying", 0.01);
						} catch (e) {
							CDiff.Log("timer failed: " + e);
						}
					}
				}
			}
			// A save made while this player was dead: the game loads them alive, so they die again.
			if (!holding && !m_dead && !m_reslain && m_sinceLoad > 5.0 && m_sinceLoad < 12.0 && CDiff.Dll("mode")) {
				local marked = 0;
				try { marked = Quest.Get("CDDeadP" + Networking.MyPlayerNum()); } catch (e) {}
				if (marked == 1) {
					m_reslain = true;
					CDiff.Log("this player was dead when the game was saved - dying again");
					CDiff.Say("You were dead when this game was saved.");
					try { Damage.Slay(CDiff.Me(), CDiff.Me()); } catch (e) { CDiff.Log("slay failed: " + e); }
				}
			}
			if (!holding && !m_dead && m_sinceLoad >= 12.0) {
				m_aliveTick += dt;
				if (m_aliveTick > 5.0) {
					m_aliveTick = 0.0;
					local mine = Networking.MyPlayerNum();
					CDiff.MarkDead(mine, false);
					CDiff.ForEachOther(function(p) { Networking.SendToProxy(p, p, "CDAlive", mine); });
				}
			}
			if (holding && !m_dead) EnterDead();
			else if (!holding && m_dead) LeaveDead();

			if (m_dead) DeadUpdate(dt);
			else if (m_deadPlayers.len() > 0) SendStats(dt);
		}

		//--- what a spectator sees of the player they watch ------------------------------------------------

		function Clamp(v, hi)
		{
			if (v == null) return hi;
			v = v.tointeger();
			if (v < 0) return 0;
			if (v > hi) return hi;
			return v;
		}

		// Four times a second the DLL is told how many nanites this player has, so that it never asks
		// the game to take a reconstruction cost the player cannot cover. Changes are logged.
		function NaniteWatch(dt)
		{
			m_nanTick += dt;
			if (m_nanTick < 0.25) return;
			m_nanTick = 0.0;
			local n = MyNanites();
			CDiff.Dll("nan_" + (n == null ? -1 : n));
			if (n == m_nanLast) return;
			m_nanLast = n;
			CDiff.Log("my nanites: " + n + " -" + NaniteItems());
		}

		function NaniteItems()
		{
			local all = "";
			try {
				foreach (l in Link.GetAll(LinkTools.LinkKindNamed("Contains"), CDiff.Me(), 0)) {
					local it = sLink(l).To();
					local nm = ShockGame.GetArchetypeName(it);
					if (nm.tolower().find("nanite") != null)
						all += " " + nm + "(" + it + ")=" + Property.Get(it, "StackCount") + (Networking.IsProxy(it) ? " proxy" : " mine");
				}
			} catch (e) { all += " ? " + e; }
			return all + " (player " + CDiff.Me() + ")";
		}

		// This machine's player's nanites, or null if they cannot be read.
		function MyNanites()
		{
			try {
				foreach (l in Link.GetAll(LinkTools.LinkKindNamed("Contains"), CDiff.Me(), 0)) {
					local it = sLink(l).To();
					if (ShockGame.GetArchetypeName(it).tolower().find("nanite") != null)
						return Property.Get(it, "StackCount").tointeger();
				}
				return 0;   // no nanite item at all
			} catch (e) {
				if (!("nanites" in m_seen)) {
					m_seen["nanites"] <- true;
					CDiff.Log("could not read nanites: " + e);
				}
			}
			return null;
		}

		// What a dead player short of the reconstruction cost still needs from a teammate: they pay what
		// they have and the teammate pays the rest. The whole cost if their own nanites cannot be read.
		function NeedFromTeammate(cost)
		{
			local mine = MyNanites();
			if (mine == null || mine <= 0) return cost;
			if (mine >= cost) return 0;
			return cost - mine;
		}

		// Living players tell the dead ones their health, psi, nanites and ammo twice a second.
		// Three numbers, each starting with the sender's player number in the low 3 bits.
		function SendStats(dt)
		{
			m_statTick += dt;
			if (m_statTick < 0.5) return;
			m_statTick = 0.0;
			local me = CDiff.Me();
			local n = Networking.MyPlayerNum() & 7;
			local hp = 0, maxhp = 0, psi = 0, maxpsi = 0, ammo = 2047, nan = 131071;
			try { hp = Clamp(Property.Get(me, "HitPoints"), 1023); } catch (e) {}
			try { maxhp = Clamp(Property.Get(me, "MAX_HP"), 1023); } catch (e) {}
			try { psi = Clamp(Property.Get(me, "PsiState", "Current Points"), 1023); } catch (e) {}
			try { maxpsi = Clamp(Property.Get(me, "PsiState", "Max Points"), 1023); } catch (e) {}
			try {
				local w = ShockGame.Equipped(0);
				if (w && Property.Possessed(w, "GunState")) ammo = Clamp(Property.Get(w, "GunState", "Ammo"), 2046);
			} catch (e) {}
			local mine = MyNanites();
			if (mine != null) nan = Clamp(mine, 131070);
			if (!("stats" in m_seen)) {
				m_seen["stats"] <- true;
				CDiff.Log("first report to a dead teammate: health " + hp + "/" + maxhp + " psi " + psi + "/" + maxpsi
					+ " nanites " + mine + " ammo " + ammo);
				try {
					local all = "";
					foreach (l in Link.GetAll(LinkTools.LinkKindNamed("Contains"), me, 0)) {
						local it = sLink(l).To();
						local nm = ShockGame.GetArchetypeName(it);
						if (nm.tolower().find("nanite") != null)
							all += " " + nm + "(" + it + ")=" + Property.Get(it, "StackCount");
					}
					CDiff.Log("nanite items carried:" + all);
				} catch (e) { CDiff.Log("nanite items: " + e); }
			}
			local a = n | (hp << 3) | (maxhp << 13);
			local b = n | (psi << 3) | (maxpsi << 13);
			local c = n | (ammo << 3) | (nan << 14);
			local dead = m_deadPlayers;
			CDiff.ForEachOther(function(p) {
				if (!(CDiff.Num(p) in dead)) return;
				Networking.SendToProxy(p, p, "CDStatA", a);
				Networking.SendToProxy(p, p, "CDStatB", b);
				Networking.SendToProxy(p, p, "CDStatC", c);
			});
		}

		function StatsOf(n)
		{
			if (m_stats == null) m_stats = {};
			if (!(n in m_stats)) m_stats[n] <- { hp = -1, maxhp = 0, psi = -1, maxpsi = 0, ammo = 2047, nan = 131071 };
			return m_stats[n];
		}

		function OnCDStatA(m)
		{
			Seen("CDStatA", m);
			local v = CDiff.ToNum(m.data);
			if (v == null) return;
			local st = StatsOf(v & 7);
			st.hp = (v >> 3) & 1023;
			st.maxhp = (v >> 13) & 1023;
		}

		function OnCDStatB(m)
		{
			local v = CDiff.ToNum(m.data);
			if (v == null) return;
			local st = StatsOf(v & 7);
			st.psi = (v >> 3) & 1023;
			st.maxpsi = (v >> 13) & 1023;
		}

		function OnCDStatC(m)
		{
			local v = CDiff.ToNum(m.data);
			if (v == null) return;
			local st = StatsOf(v & 7);
			st.ammo = (v >> 3) & 2047;
			st.nan = (v >> 14) & 131071;
		}

		// One line for the player being watched; empty until their first report arrives.
		function StatsLine(obj)
		{
			local n = CDiff.Num(obj) & 7;
			if (m_stats == null || !(n in m_stats)) return "";
			local st = m_stats[n];
			if (st.hp < 0) return "";
			local line = "Health " + st.hp + "/" + st.maxhp;
			if (st.maxpsi > 0) line += "    Psi " + st.psi + "/" + st.maxpsi;
			if (st.nan != 131071) line += "    Nanites " + st.nan;
			if (st.ammo != 2047) line += "    Ammo " + st.ammo;
			return line;
		}

		//--- dying ------------------------------------------------------------------------------------------

		function EnterDead()
		{
			m_dead = true;
			m_target = 0;
			m_paidForMe = false;
			m_toldUnpaid = false;
			m_tick = 1.0;
			m_announce = 0.0;
			m_releaseWait = -1.0;
			m_allDead = -1.0;
			m_askWait = 0.0;
			m_keys = CDiff.Dll("keys");   // whatever is held down right now does not count as a press
			CDiff.MarkDead(Networking.MyPlayerNum(), true);
			CDiff.Log("local player is dead and held");
			CDiff.SendAll("CDDead", Networking.MyPlayerNum());
			// The death sequence fades the screen out.
			try { ShockGame.StartFadeIn(1500, 0, 0, 0); } catch (e) {}
		}

		function LeaveDead()
		{
			m_dead = false;
			m_releaseWait = -1.0;
			CDiff.MarkDead(Networking.MyPlayerNum(), false);
			CDiff.Log("local player is alive again");
			try { Camera.DynamicAttach(CDiff.Me()); } catch (e) { CDiff.Log("camera return failed: " + e); }
			if (m_cam) {
				try { Object.Destroy(m_cam); } catch (e) {}
				m_cam = 0;
			}
			try { ShockGame.OverlayChange(kOverlayCrosshair, kOverlayModeOn); } catch (e) {}
			m_camPos = null;
			m_target = 0;
			CDiff.SendAll("CDAlive", Networking.MyPlayerNum());
		}

		function LivingOthers()
		{
			local out = [];
			local dead = m_deadPlayers;
			CDiff.ForEachOther(function(p) {
				if (!(CDiff.Num(p) in dead) && Object.Exists(p)) out.push(p);
			});
			return out;
		}

		// Third-person view: a camera object of our own follows a few feet behind the teammate.
		function Watch(obj)
		{
			m_target = obj;
			m_camPos = null;
			m_camFace = null;
			m_meFace = null;
			m_diag = 8.0;
			try {
				if (!m_cam || !Object.Exists(m_cam)) {
					m_cam = Object.Create(-1);
					Object.SetName(m_cam, "CDiffSpectatorCamera");
					CDiff.Log("spectator camera created (" + m_cam + ")");
				}
				FollowCamera(0.0);
				Camera.DynamicAttach(m_cam);
				CDiff.Log("watching p" + CDiff.Num(obj) + " in third person");
			} catch (e) {
				CDiff.Log("third-person camera failed (" + e + ") - using the teammate's own view");
				m_cam = 0;
				try { Camera.DynamicAttach(obj); } catch (e2) { CDiff.Log("camera attach failed: " + e2); }
			}
		}

		function FollowCamera(dt)
		{
			if (!m_cam || !m_target || !Object.Exists(m_target)) return;
			local pos = Object.Position(m_target);
			if (m_camFace == null) {
				// Start behind the teammate. From here on only the mouse turns the view.
				m_orbitYaw = Object.Facing(m_target).z;
				m_orbitPitch = 14.0;
			}
			// The point the camera circles and looks at. Only this is smoothed (other players' positions
			// arrive in steps); the camera is then placed exactly, so the teammate stays dead centre.
			local head = vector(pos.x, pos.y, pos.z + 2.0);
			if (m_camPos != null && dt > 0.0) {
				local k = dt * 14.0;
				if (k > 1.0) k = 1.0;
				local dx = head.x - m_camPos.x;
				local dy = head.y - m_camPos.y;
				local dz = head.z - m_camPos.z;
				if (dx * dx + dy * dy + dz * dz < 400.0) {   // a jump (teleport, level change) snaps
					head = vector(m_camPos.x + dx * k, m_camPos.y + dy * k, m_camPos.z + dz * k);
				}
			}
			m_camPos = head;

			local heading = m_orbitYaw;
			local h = heading * 0.0174532925;
			local pr = m_orbitPitch * 0.0174532925;
			local dist = 7.0;
			local want = vector(head.x - cos(h) * cos(pr) * dist, head.y - sin(h) * cos(pr) * dist,
			                    head.z + sin(pr) * dist);
			// Keep the camera on this side of any wall: slide it in along the same line of sight.
			local hit = vector();
			local blocked = false;
			try { blocked = Engine.PortalRaycast(head, want, hit); } catch (e) {}
			if (blocked) {
				want = vector(head.x + (hit.x - head.x) * 0.85, head.y + (hit.y - head.y) * 0.85,
				              head.z + (hit.z - head.z) * 0.85);
			}
			Object.Teleport(m_cam, want, vector(0, m_orbitPitch, heading));
			m_camFace = Object.Facing(m_cam);

			if (m_diag > 0.0) {
				m_diag -= dt;
				m_diagTick += dt;
				if (m_diagTick >= 1.0) {
					m_diagTick = 0.0;
					local mouse = ND.g_PlayerCore.m_mouse;
					CDiff.Log("cam diag: set " + vector(0, m_orbitPitch, heading) + " view " + Camera.GetFacing()
						+ " orbit " + m_orbitYaw + "," + m_orbitPitch + " mouse pixels " + m_mouseSeen);
				}
			}
		}

		function WatchNext() { WatchStep(1); }
		function WatchPrev() { WatchStep(-1); }

		function WatchStep(step)
		{
			local living = LivingOthers();
			if (living.len() == 0) return;
			local i = living.find(m_target);
			local n = living.len();
			local next = living[(i == null) ? 0 : (i + step + n) % n];
			if (next != m_target) Watch(next);
		}

		function AngleDiff(a, b)
		{
			local d = (a - b) % 360.0;
			if (d > 180.0) d -= 360.0;
			if (d < -180.0) d += 360.0;
			return d;
		}

		// Turn mouse movement into the orbit angles. With the cursor showing, its place on screen is the
		// angle (centre = behind the teammate, a full screen width = a full turn). Without it, whatever
		// mouse-look did to our camera since the last frame is added on.
		function ReadMouse()
		{
			local cursor = false;
			try { cursor = ShockGame.MouseCursor() ? true : false; } catch (e) {}
			if ((cursor ? 1 : 0) != m_mouseMode) {
				m_mouseMode = cursor ? 1 : 0;
				CDiff.Log("spectator camera: " + (cursor ? "cursor position" : "mouse-look") + " turns the view");
			}
			// No crosshair, and nothing in the world lights up under it.
			ND.g_PlayerCore.m_mouseOverUi = true;
			try { ShockGame.OverlayChange(kOverlayCrosshair, kOverlayModeOff); } catch (e) {}
			if (cursor) {
				local half = ND.GetCanvasSize();   // centre of the screen
				local mouse = ND.g_PlayerCore.m_mouse;
				if (half.x > 0 && half.y > 0) {
					m_orbitYaw = (0.5 - mouse.x.tofloat() / (half.x * 2)) * 360.0;
					m_orbitPitch = 14.0 + (mouse.y.tofloat() / (half.y * 2) - 0.5) * -100.0;
				}
			} else {
				// Scripts cannot see mouse movement in mouse-look; the DLL reads it from the game's
				// input library. Mouse right turns the view right, mouse down looks from higher up.
				local dx = CDiff.Dll("mdx");
				local dy = CDiff.Dll("mdy");
				if (m_meFace == null) {
					m_meFace = true;   // first frame: throw away what built up before spectating
				} else {
					m_orbitYaw -= dx * 0.2;
					m_orbitPitch += dy * 0.2;
					m_mouseSeen += (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
				}
				if (m_orbitYaw > 360.0) m_orbitYaw -= 360.0;
				if (m_orbitYaw < -360.0) m_orbitYaw += 360.0;
			}
			if (m_orbitPitch > 70.0) m_orbitPitch = 70.0;
			if (m_orbitPitch < -20.0) m_orbitPitch = -20.0;
		}

		function DeadUpdate(dt)
		{
			local living = LivingOthers();

			// Nobody left: game over for everyone.
			if (living.len() == 0) {
				if (m_allDead < 0) m_allDead = 0.0;
				m_allDead += dt;
				DrawBanner("Everyone is dead.", (CDiff.Dll("iron") == 2) ? "Hardcore: the game is over." : "Loading the last save...");
				if (m_allDead > 4.0) GameOver();
				return;
			}
			m_allDead = -1.0;

			if (living.find(m_target) == null) Watch(living[0]);
			try { ReadKeys(); } catch (e) {
				if (m_tick > 0.9) CDiff.Log("key read failed: " + e);
			}
			try { ReadMouse(); } catch (e) {
				if (m_tick > 0.9) CDiff.Log("mouse read failed: " + e);
			}
			if (m_cam) {
				try { FollowCamera(dt); } catch (e) {
					if (m_tick > 0.9) CDiff.Log("camera follow failed: " + e);
				}
			}

			// A respawn was requested; if the game did not act on it, push it through.
			if (m_releaseWait >= 0) {
				m_releaseWait += dt;
				if (m_releaseWait > 1.5) {
					m_releaseWait = -1.0;
					CDiff.Dll("release" + m_releaseKind);
					if (!CDiff.Dll("force")) CDiff.Log("respawn did not happen and could not be forced");
				}
			}

			m_announce += dt;
			if (m_announce > 5.0) {
				m_announce = 0.0;
				CDiff.SendAll("CDDead", Networking.MyPlayerNum());
				if (m_toldUnpaid) CDiff.SendAll("CDUnpaid", Networking.MyPlayerNum());
			}

			m_tick += dt;
			if (m_tick > 0.5) {
				m_tick = 0.0;
				if (m_releaseWait < 0 && m_mapWait <= 0.0) CheckRevive();
			}

			if (m_askWait > 0.0) m_askWait -= dt;
			local line2 = "Waiting for a teammate to activate this deck's reconstruction machine.";
			if (m_toldUnpaid) {
				local cost = CDiff.Dll("rezcost");
				local need = NeedFromTeammate(cost);
				if (CanUseNanitesOf(m_target, need)) {
					line2 = "[" + CDiff.KEY_PAY_NAME + "] Reconstruct using " + need + " of " + CDiff.Name(m_target) + "'s nanites";
					if (need < cost) line2 += " (you pay the other " + (cost - need) + ")";
				} else {
					line2 = "Reconstruction costs " + cost + " nanites. You are " + need + " short and " + CDiff.Name(m_target) + " cannot cover it.";
				}
			}
			DrawBanner("Spectating " + CDiff.Name(m_target) + (living.len() > 1 ? "   [Left click] next   [Right click] previous" : ""), line2, StatsLine(m_target));
		}

		function CheckRevive()
		{
			local active = 0;
			try { active = Quest.Get("AllowRespawn"); } catch (e) {}
			if (!active) return;

			local cost = CDiff.Dll("rezcost");
			if (cost == 0 || m_paidForMe) { Release(1); return; }
			// Already known to be short of nanites, and a dead player cannot pick any up: wait for R.
			if (m_toldUnpaid) return;
			local paid = (CDiff.Dll("pay") == 1);
			if (paid) {
				CDiff.Say(cost + " nanites used in reconstruction.");
				Release(1);
			} else if (!m_toldUnpaid) {
				m_toldUnpaid = true;
				CDiff.Log("cannot pay " + cost + " nanites; carrying:" + NaniteItems());
				CDiff.SendAll("CDUnpaid", Networking.MyPlayerNum());
			}
		}

		// kind 1: at the deck's machine. kind 2: at the level's respawn point.
		function Release(kind)
		{
			CDiff.Log("requesting respawn, kind " + kind);
			m_releaseKind = kind;
			m_releaseWait = 0.0;
			CDiff.Dll("release" + kind);
			// The game's own player script finishes dying when this timer fires; the DLL now lets it through.
			try {
				local ps = ND.g_PlayerCore.m_player;
				if (ps) ps.SetOneShotTimer.call(ps, "FinishDying", 0.1);
			} catch (e) {
				CDiff.Log("timer failed: " + e);
			}
		}

		// Everyone is dead. The host loads the session's newest save, which takes every player with it;
		// if that does not happen within a few seconds the game ends as it used to.
		function GameOver()
		{
			if (m_over) return;
			m_over = true;
			m_overWait = 0.0;
			m_overLoad = false;
			if (CDiff.Dll("iron") == 2) {
				// Hardcore: nothing is loaded. The host's DLL deletes the session's saves; every machine
				// shows the banner for a few seconds and then ends the game.
				m_overHard = true;
				if (CDiff.Dll("host")) CDiff.Dll("wipe");
				CDiff.Log("everyone is dead - Hardcore: the session's saves are deleted and the game ends");
				return;
			}
			if (CDiff.Dll("host")) {
				local slot = CDiff.Dll("lastslot");
				if (slot) {
					slot -= 100;
					m_overLoad = true;
					CDiff.Log("everyone is dead - loading the last save (slot " + slot + ")");
					// The DLL calls the routine behind the in-game Load menu, which takes every player along.
					if (!CDiff.Dll("mpload_" + (slot + 100))) {
						CDiff.Log("the load could not be started");
						m_overLoad = false;
					}
				} else {
					CDiff.Log("everyone is dead - no save of this session found");
				}
			} else {
				m_overLoad = true;   // the host loads; wait for it
				CDiff.Log("everyone is dead - waiting for the host to load the last save");
			}
			if (!m_overLoad) EndForGood();
		}

		// Runs every frame once the game is over, until a load replaces this script.
		function OverUpdate(dt)
		{
			if (m_overHard) {
				DrawBanner("Everyone is dead.", "Hardcore: the game is over. Its saves were deleted.");
				m_overWait += (dt > 0.1) ? 0.1 : dt;
				if (m_overWait > 6.0) {
					m_overHard = false;
					EndForGood();
				}
				return;
			}
			if (!m_overLoad) return;
			DrawBanner("Everyone is dead.", "Loading the last save...");
			m_overWait += (dt > 0.1) ? 0.1 : dt;
			if (m_overWait > (CDiff.Dll("host") ? 8.0 : 15.0)) {
				m_overLoad = false;
				CDiff.Log("the last save did not load - ending the game");
				EndForGood();
			}
		}

		function EndForGood()
		{
			CDiff.Log("ending the game");
			CDiff.Dll("reset");
			try { ShockGame.EndGame(); } catch (e) { CDiff.Log("EndGame failed: " + e); }
		}

		function DrawBanner(line1, line2, stats = "")
		{
			try {
				local size = ND.GetCanvasSize();
				local w = int_ref();
				local h = int_ref();
				ShockOverlay.GetStringSize(line1, w, h);
				// ND.GetCanvasSize() gives the centre of the screen (half its size).
				local cx = size.x;
				local y = (size.y * 2 * 0.66).tointeger();
				ND.SetTextColor(255, 255, 255);
				ND.DrawString(line1, (cx - w.tointeger() / 2).tointeger(), y);
				if (stats != "") {
					local ws = int_ref();
					local hs = int_ref();
					ShockOverlay.GetStringSize(stats, ws, hs);
					y += h.tointeger() + 6;
					ND.SetTextColor(140, 230, 140);
					ND.DrawString(stats, (cx - ws.tointeger() / 2).tointeger(), y);
				}
				if (line2 != "") {
					local w2 = int_ref();
					local h2 = int_ref();
					ShockOverlay.GetStringSize(line2, w2, h2);
					ND.SetTextColor(200, 200, 220);
					ND.DrawString(line2, (cx - w2.tointeger() / 2).tointeger(), y + h.tointeger() + 6);
				}
			} catch (e) {
			}
		}

		//--- keys and console -------------------------------------------------------------------------------

		// Buttons and keys come from the DLL (bits: 1 left button, 2 right button, 4 R, 8 Space), because
		// in mouse-look the script layer is not told about clicks. Acts once per press.
		function ReadKeys()
		{
			local now = CDiff.Dll("keys");
			local pressed = now & ~m_keys;
			m_keys = now;
			if (pressed & 1) WatchNext();
			else if (pressed & 2) WatchPrev();
			else if (pressed & 8) WatchNext();
			if (pressed & 4) AskToPay();
		}

		// Logs the first arrival of each kind of message from another player.
		function Seen(name, m)
		{
			if (name in m_seen) return;
			m_seen[name] <- true;
			CDiff.Log("<- first " + name + " received (" + m.data + ")");
		}

		// A dead player who cannot pay may be reconstructed with the nanites of the teammate they are
		// watching, once this deck's machine is active. An unknown nanite count is allowed through: the
		// teammate's own machine has the final say when it tries to pay.
		function CanUseNanitesOf(obj, cost)
		{
			if (!obj || !m_toldUnpaid || m_paidForMe) return false;
			local n = CDiff.Num(obj) & 7;
			if (m_stats == null || !(n in m_stats)) return true;
			local st = m_stats[n];
			return st.nan == 131071 || st.nan >= cost;
		}

		// The request carries who is asking (low 3 bits) and how many nanites they are short.
		function AskToPay()
		{
			if (m_askWait > 0.0 || !m_target) return;
			local need = NeedFromTeammate(CDiff.Dll("rezcost"));
			if (need <= 0 || !CanUseNanitesOf(m_target, need)) return;
			m_askWait = 1.5;
			CDiff.Send(m_target, "CDPayFor", (Networking.MyPlayerNum() & 7) | (need << 3));
		}

		// Runs on the living teammate's machine.
		function OnCDPayFor(m)
		{
			Seen("CDPayFor", m);
			local v = CDiff.ToNum(m.data);
			if (v == null || m_dead) return;
			local n = v & 7;
			local need = v >> 3;
			local who = Networking.PlayerNumToObj(n);
			// Asked again before my answer arrived: answer again, charge once.
			if (n in m_paidFor) {
				CDiff.Send(who, "CDPaid", m_paidFor[n]);
				return;
			}
			local active = 0;
			try { active = Quest.Get("AllowRespawn"); } catch (e) {}
			if (!active) {
				CDiff.Log("p" + n + " asked for my nanites but no reconstruction machine is active");
				return;
			}
			local cost = CDiff.Dll("rezcost");
			if (need < 1 || need > cost) need = cost;
			local paid = (cost == 0) || (CDiff.Dll("pay_" + need) == 1);
			if (paid) {
				m_paidFor[n] <- need;
				CDiff.Say(CDiff.Name(who) + " used " + need + " of your nanites for reconstruction.");
				CDiff.Send(who, "CDPaid", need);
				if (n in m_unpaid) delete m_unpaid[n];
			} else {
				CDiff.Log("p" + n + " asked for " + need + " of my nanites but I cannot pay");
			}
		}

		// Host console: set cd_revive 1
		function OnConfigChange(config, value)
		{
			if (config != CDiff.REVIVE_CONFIG || value == 0) return;
			Debug.Command("set", CDiff.REVIVE_CONFIG + " 0");
			if (!Networking.IsMultiplayer() || !Networking.AmHost()) return;
			CDiff.Log("host asked for everyone to respawn");
			CDiff.SendAll("CDReviveAll", 0);
			if (m_dead) Release(2);
		}

		//--- messages from the other players ----------------------------------------------------------------

		function OnCDDead(m)
		{
			Seen("CDDead", m);
			local n = CDiff.ToNum(m.data);
			if (n == null) return;
			CDiff.MarkDead(n, true);
			if (!(n in m_deadPlayers)) {
				m_deadPlayers[n] <- true;
				if (!m_dead) CDiff.Say(CDiff.Name(Networking.PlayerNumToObj(n)) + " is dead. Activate this deck's reconstruction machine to bring them back.", 8000);
			}
		}

		function OnCDAlive(m)
		{
			local n = CDiff.ToNum(m.data);
			if (n == null) return;
			CDiff.MarkDead(n, false);
			if (n in m_deadPlayers) delete m_deadPlayers[n];
			if (n in m_unpaid) delete m_unpaid[n];
			if (n in m_paidFor) delete m_paidFor[n];
		}

		function OnCDUnpaid(m)
		{
			local n = CDiff.ToNum(m.data);
			if (n == null) return;
			if (!(n in m_unpaid)) {
				m_unpaid[n] <- true;
				if (!m_dead) CDiff.Say(CDiff.Name(Networking.PlayerNumToObj(n)) + " cannot pay for reconstruction. They can use your nanites while they watch you.", 8000);
			}
		}

		// The teammate paid their part (m.data nanites); pay the rest ourselves, then be rebuilt.
		function OnCDPaid(m)
		{
			if (m_paidForMe) return;
			local cost = CDiff.Dll("rezcost");
			local theirs = CDiff.ToNum(m.data);
			if (theirs == null || theirs < 1 || theirs > cost) theirs = cost;
			local mine = cost - theirs;
			local ok = (mine <= 0) || (CDiff.Dll("pay_" + mine) == 1);
			CDiff.Log("a teammate paid " + theirs + " towards my reconstruction; my own " + mine + (ok ? " paid" : " could NOT be paid"));
			if (mine > 0 && ok) CDiff.Say(mine + " of your nanites and " + theirs + " of a teammate's used in reconstruction.");
			m_paidForMe = true;
		}

		function OnCDReviveAll(m)
		{
			if (m_dead) Release(2);
		}
	}

	ND.g_PlayerCore.AddHandler(ND.CDiffHandler());

	CDiff.Log("ready");
});
