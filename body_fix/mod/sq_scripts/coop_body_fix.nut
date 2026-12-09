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

print("[BodyFix] coop_body_fix.nut 0.0.3 loading");

if (!("ND" in getroottable()) || !("g_PlayerCore" in ::ND)) {
	print("[BodyFix] Nightdive's remaster mod (ND script library) is not loaded - disabled");
	return;
}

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
