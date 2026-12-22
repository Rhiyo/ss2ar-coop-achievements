//============================================================================================================
//
//  Co-op Body Fix - System Shock 2: 25th Anniversary Remaster
//
//  The bug: after a save is loaded in co-op, the bodies of enemies that were already dead are missing
//  for every player except the host. On a joining player's machine such a body starts out right
//  (lying where the save has it), and a fraction of a second after the load the game starts it up
//  again as if it were alive: it is put into its standing animation and its place is lost, so it
//  ends up at the origin of the map where nobody can see or loot it.
//
//  The game only does that to dead enemies that still have physics on the joining machine. So, on
//  the first frames after every load, this script takes the physics away from each dead enemy that
//  is a copy of the host's object. The body then stays exactly as saved.
//
//  Nothing is sent over the network and nothing is stored in the save. The host's own objects are
//  never touched. Does nothing in single player.
//
//  Needs Nightdive's own "System Shock 2: 25th Anniversary Remaster" mod enabled (it provides the ND
//  script library this file builds on). Logs to kexengine.log with the prefix [BodyFix].
//
//============================================================================================================

print("[BodyFix] coop_body_fix.nut 0.0.5-dev3 loading");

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

::NDLate.Wait("BodyFix", function() {

	// The file can be present twice (enabled as a mod and installed as an always-on script).
	if ("CoopBodyFixLoaded" in getroottable()) {
		print("[BodyFix] already loaded - skipping the second copy");
		return;
	}
	::CoopBodyFixLoaded <- true;

	// The game makes a fresh copy of this handler for every load, so "first frames" means "first frames
	// after a load".
	class ND.CoopBodyFixHandler
	{
		m_name = "CoopBodyFixHandler";
		m_time = 0.0;      // seconds since the load, with the first frames' huge time step counted as short
		m_done = null;     // object -> true once its physics has been taken away
		m_count = 0;
		m_reported = false;

		function Init()
		{
			m_done = {};
		}

		function OnFrameUpdate(dt)
		{
			// The game restarts the bodies about a tenth of a second after the load; two seconds is plenty.
			if (m_done == null || m_time > 2.0) {
				if (m_done != null && !m_reported) {
					m_reported = true;
					if (m_count) print("[BodyFix] kept " + m_count + " dead enemies' bodies in place after the load");
				}
				return;
			}
			m_time += (dt > 0.1) ? 0.1 : dt;
			try {
				if (!Networking.IsMultiplayer()) { m_time = 99.0; m_reported = true; return; }
				local monsters = Object.Named("Monsters");
				if (!monsters) return;
				for (local o = 1; o < 4096; o++) {
					if (o in m_done) continue;
					if (!Object.Exists(o) || !Object.InheritsFrom(o, monsters)) continue;
					if (!Property.Possessed(o, "HitPoints") || Property.Get(o, "HitPoints") > 0) continue;
					if (!Networking.IsProxy(o)) continue;   // the host's own object: leave it alone
					m_done[o] <- true;
					if (!Physics.HasPhysics(o)) continue;
					Physics.DeregisterModel(o);
					m_count++;
				}
			} catch (e) {
				if (!m_reported) {
					m_reported = true;
					print("[BodyFix] failed: " + e);
				}
				m_time = 99.0;
			}
		}
	}

	ND.g_PlayerCore.AddHandler(ND.CoopBodyFixHandler());

	print("[BodyFix] ready");
});
