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


// FILE: MarketWindow.h ///////////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 15/12/2026
// The market of oil, war gear and uranium (RebornEconomy.h) and the small strip at the top of the
// screen that shows the stores. Both are drawn in code. They read the logic and send orders, nothing else.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

void UpdateMarketWindow();		///< call every frame: makes, places, shows and hides the window and the strip
void ToggleMarketWindow();		///< opens or closes the market
Bool CloseMarketWindow();			///< closes the market, returns TRUE if it was open
void FreeMarketWindow();			///< forgets everything of the last game
