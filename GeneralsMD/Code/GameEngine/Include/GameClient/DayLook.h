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


// FILE: DayLook.h ////////////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// Morning, noon, evening, night and rain in matches with days (RebornEconomy.h). Only a picture:
// nothing of it reaches the logic.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

void DrawDayLook();							///< call after the world is drawn and before everything that belongs to the screen
Bool IsDayLookOn();							///< the player's setting, kept in the options file
void SetDayLookOn( Bool on );
