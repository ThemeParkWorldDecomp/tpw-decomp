// PatrolManager.cpp: the patrol-manager mod's list of staff and numbered patrol zones on the park map (TPW_MOD_HOOK
// patrol_manager). Not the original's: the map calls it only with gModPatrolManager set (include/PatrolManager.h).
// A zone is a box of map cells. The staff keep it as the original's own patrol area (CStaff::SetPatrolArea), which the
// park's save holds; staff with the same box are in the same zone. What the save has no place for, the zones' numbers
// and the zones nobody is in, is kept in a small file of the mod's own beside the player's saves.

