/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers and contributors
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: CommanderBoard.h /////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 13/12/2026
// Ranks the players of a running game by score, and lets the local player send money to allies.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

void UpdateCommanderBoard();	///< call every frame: makes, places, shows and hides the window
void ToggleCommanderBoard();	///< next view: one line with the leader, the whole board, nothing
void FreeCommanderBoard();		///< frees the texts of the board
