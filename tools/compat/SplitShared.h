// Wire format shared by the client and server halves of splitscreen.
//
// Extra local players have no engine connection. Their traffic rides on player 1's connection as
// MID_SPLITSCREEN, followed by a SplitMsg id.
#pragma once

#define MID_SPLITSCREEN 246		// free in Game/Shared/MsgIds.h

enum SplitMsg
{
	kSplitMsg_Want = 1,		// C->S: spawn player 2 if there isn't one
	kSplitMsg_State,		// S->C: object, model, teleport code and position, movement tuning
	kSplitMsg_Trackers,		// C->S: animation trackers of the body (same layout as player 1's)
	kSplitMsg_Move,			// C->S: position, view, posture and animation
	kSplitMsg_Regroup,		// C->S: bring player 2 back to player 1
	kSplitMsg_Fire,			// C->S: one shot of player 2's
	kSplitMsg_Reload,		// C->S: player 2 started reloading
	kSplitMsg_NextWeapon,	// C->S: player 2 put the weapon away for the next one
	kSplitMsg_Activate,	// C->S: player 2's Use button on a pickup or object
	kSplitMsg_Revive,	// C->S: player 1 held Use beside player 2 long enough
	kSplitMsg_Gear,		// C->S: player 2 uses gear (a medkit)
	kSplitMsg_TestHurt,	// C->S: test runs only, damage player 2 or player 1
	kSplitMsg_ReviveP1,	// C->S: player 2 held Use beside player 1 long enough
	kSplitMsg_TestP1Use,	// C->S: test runs only, player 1 uses (picks up) an item
	kSplitMsg_SlowMo,	// C->S: player 2's RB: start slow-mo on their meter, or end the one they started
	kSplitMsg_Flashlight,	// C->S: player 2's flashlight is on/off (bool): the AI's beam stimulus
	kSplitMsg_TestP1At,		// C->S: test runs only, put player 1 at a position (vector) and yaw (float)
	kSplitMsg_DropWeapon,	// C->S: player 2 held Y: drop the gun in hand as a pickup, as stock "drop weapon"
};

// MID_SLOWMO start's activator id when player 2 started it (they have no client id). Player 1's
// client then treats it like a scripted slow-mo: their meter doesn't drain, RB doesn't end it.
#define SPLIT_SLOWMO_SEAT 0xFFFFFFF0u

// Distance to the side of player 1 at which player 2 appears.
#define SPLIT_SPAWN_DIST 80.0f

// A player without a connection must not send: SendToClient treats a NULL client as "everyone",
// which would hand player 2's health, ammo and state to player 1's HUD.
#define SplitSendToPlayer(msg, client, flags) \
	((client) ? g_pLTServer->SendToClient((msg), (client), (flags)) : LT_OK)
