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

// FILE: CommanderBoard.cpp ///////////////////////////////////////////////////////////////////////
// GeneralsReborn @feature hajiabbasi 13/12/2026
// A small window at the top of the screen. It starts as one line that names the player with the
// highest score. A click on that line (or the key of TOGGLE_COMMANDER_BOARD) opens the whole board,
// which has buttons to send money to the allies of the local player.
// The score is the one of the score screen, so the board and the end of the game agree.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/CommanderBoard.h"

#include "Common/GameAudio.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Recorder.h"
#include "Common/ScoreKeeper.h"

#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Mouse.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/VictoryConditions.h"

#include "GameNetwork/GameInfo.h"

#include <Utility/algorithm_adapter.h>

//-------------------------------------------------------------------------------------------------

enum BoardView
{
	BOARD_LINE,
	BOARD_FULL,
	BOARD_HIDDEN,

	BOARD_VIEW_COUNT
};

enum BoardColumn
{
	COLUMN_RANK,
	COLUMN_NAME,
	COLUMN_ARMY,
	COLUMN_KILLS,
	COLUMN_SCORE,

	COLUMN_COUNT
};

enum
{
	GIFT_COUNT = 3,
	BOARD_REFRESH_FRAMES = LOGICFRAMES_PER_SECOND / 2,
	HIT_NOTHING = -1,
	HIT_TITLE = -2,	// other hits are row * GIFT_COUNT + gift
};

static const Int s_giftAmounts[GIFT_COUNT] = { 1000, 5000, 10000 };

struct BoardRow
{
	Player *player;
	Int slotIndex;
	Int score;
	Int kills;
	Bool isDefeated;
	Bool canReceive;	///< a living ally of the local player, who is alive as well
};

// The window is found by its id every time, because the window manager destroys all windows between games.
static BoardView s_view = BOARD_LINE;
static BoardRow s_rows[MAX_SLOTS];
static Int s_rowCount = 0;
static Bool s_hasAlly = FALSE;
static UnsignedInt s_refreshFrame = 0;
static Int s_pressed = HIT_NOTHING;

// Texts
static DisplayString *s_title = nullptr;
static DisplayString *s_heads[COLUMN_COUNT + 1];	///< the last one belongs to the gift buttons
static DisplayString *s_cells[MAX_SLOTS][COLUMN_COUNT];
static DisplayString *s_gifts[GIFT_COUNT];

// Layout in pixels, relative to the window
static Int s_pad = 0;
static Int s_lineHeight = 0;
static Int s_width = 0;
static Int s_height = 0;
static Int s_columnX[COLUMN_COUNT];
static Int s_columnWidth[COLUMN_COUNT];
static Int s_giftX[GIFT_COUNT];
static Int s_giftWidth = 0;

//-------------------------------------------------------------------------------------------------

static NameKeyType getBoardId()
{
	static const NameKeyType id = NAMEKEY("CommanderBoard:Window");
	return id;
}

static GameWindow *findBoard()
{
	return TheWindowManager ? TheWindowManager->winGetWindowFromId(nullptr, getBoardId()) : nullptr;
}

//-------------------------------------------------------------------------------------------------
static void setText(DisplayString *&string, const UnicodeString &text)
{
	if (!string)
		string = TheDisplayStringManager->newDisplayString();

	GameFont *font = TheWindowManager->winFindFont("Arial", TheGlobalLanguageData->adjustFontSize(9), TRUE);
	if (string->getFont() != font)
		string->setFont(font);

	if (string->getText().compare(text) != 0)
		string->setText(text);
}

//-------------------------------------------------------------------------------------------------
static void freeText(DisplayString *&string)
{
	if (string && TheDisplayStringManager)
		TheDisplayStringManager->freeDisplayString(string);
	string = nullptr;
}

//-------------------------------------------------------------------------------------------------
static UnicodeString formatNumber(Int value)
{
	UnicodeString text;
	if (value >= 1000000)
		text.format(L"%d,%03d,%03d", value / 1000000, (value / 1000) % 1000, value % 1000);
	else if (value >= 1000)
		text.format(L"%d,%03d", value / 1000, value % 1000);
	else
		text.format(L"%d", value);
	return text;
}

//-------------------------------------------------------------------------------------------------
/** The color of the player, made lighter when it is too dark to read on the board */
//-------------------------------------------------------------------------------------------------
static Color getNameColor(Player *player)
{
	const Int wanted = 130;
	UnsignedByte red, green, blue, alpha;
	GameGetColorComponents(player->getPlayerColor(), &red, &green, &blue, &alpha);

	const Int brightness = (red * 30 + green * 59 + blue * 11) / 100;
	if (brightness >= wanted)
		return player->getPlayerColor();

	const Int mix = (wanted - brightness) * 100 / (255 - brightness);
	return GameMakeColor(
		(UnsignedByte)(red + (255 - red) * mix / 100),
		(UnsignedByte)(green + (255 - green) * mix / 100),
		(UnsignedByte)(blue + (255 - blue) * mix / 100), 255);
}

//-------------------------------------------------------------------------------------------------
static Bool isBoardAvailable()
{
	if (!TheGameLogic || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || TheGameLogic->isLoadingMap())
		return FALSE;

	// Missions have no list of players to rank.
	if (!TheGameInfo || !ThePlayerList || !TheVictoryConditions)
		return FALSE;

	if (!TheGameLogic->isInSkirmishGame() && !TheGameLogic->isInMultiplayerGame() && !TheGameLogic->isInReplayGame())
		return FALSE;

	return TheInGameUI->getInputEnabled() && !TheInGameUI->isQuitMenuVisible();
}

//-------------------------------------------------------------------------------------------------
static void collectRows()
{
	Player *localPlayer = ThePlayerList->getLocalPlayer();
	const Bool canGive = localPlayer && !localPlayer->isPlayerObserver() && !TheGameLogic->isInReplayGame() &&
		!TheVictoryConditions->hasSinglePlayerBeenDefeated(localPlayer);

	s_rowCount = 0;
	s_hasAlly = FALSE;

	for (Int slotIndex = 0; slotIndex < MAX_SLOTS; ++slotIndex)
	{
		const GameSlot *slot = TheGameInfo->getConstSlot(slotIndex);
		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;

		Player *player = ThePlayerList->getPlayerFromSlotIndex(slotIndex);
		if (!player)
			continue;

		BoardRow row;
		row.player = player;
		row.slotIndex = slotIndex;
		row.score = player->getScoreKeeper()->calculateScore();
		row.kills = player->getScoreKeeper()->getTotalUnitsDestroyed() + player->getScoreKeeper()->getTotalBuildingsDestroyed();
		row.isDefeated = TheVictoryConditions->hasSinglePlayerBeenDefeated(player);
		row.canReceive = canGive && player != localPlayer && !row.isDefeated &&
			localPlayer->getRelationship(player->getDefaultTeam()) == ALLIES &&
			player->getRelationship(localPlayer->getDefaultTeam()) == ALLIES;

		if (row.canReceive)
			s_hasAlly = TRUE;

		// highest score first, equal scores in the order of the slots
		Int place = s_rowCount++;
		while (place > 0 && s_rows[place - 1].score < row.score)
		{
			s_rows[place] = s_rows[place - 1];
			--place;
		}
		s_rows[place] = row;
	}
}

//-------------------------------------------------------------------------------------------------
static void layoutLine()
{
	setText(s_title, TheGameText->FETCH_OR_SUBSTITUTE("GUI:TopCommander", L"TOP COMMANDER"));

	if (s_rows[0].score > 0)
	{
		// Computer players have the name of their level, so the army says more, unless it is a random one.
		const GameSlot *slot = TheGameInfo->getConstSlot(s_rows[0].slotIndex);
		setText(s_cells[0][COLUMN_NAME], slot->isAI() && slot->getApparentPlayerTemplate() >= 0 ? slot->getApparentPlayerTemplateDisplayName() : s_rows[0].player->getPlayerDisplayName());
		setText(s_cells[0][COLUMN_SCORE], formatNumber(s_rows[0].score));
	}
	else
	{
		setText(s_cells[0][COLUMN_NAME], UnicodeString(L"-"));
		setText(s_cells[0][COLUMN_SCORE], UnicodeString::TheEmptyString);
	}

	const Int fontHeight = s_title->getFont()->height;
	s_pad = fontHeight / 2;
	s_lineHeight = fontHeight + s_pad / 2;

	s_columnX[COLUMN_NAME] = s_pad + s_title->getWidth() + s_pad;
	s_columnX[COLUMN_SCORE] = s_columnX[COLUMN_NAME] + s_cells[0][COLUMN_NAME]->getWidth() + s_pad;
	s_width = s_columnX[COLUMN_SCORE] + s_cells[0][COLUMN_SCORE]->getWidth() + s_pad + fontHeight + s_pad / 2;
	s_height = s_lineHeight;
}

//-------------------------------------------------------------------------------------------------
static void layoutFull()
{
	Int row, column, gift;

	setText(s_title, TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderBoard", L"COMMANDERS"));
	setText(s_heads[COLUMN_RANK], UnicodeString(L"#"));
	setText(s_heads[COLUMN_NAME], TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderName", L"Commander"));
	setText(s_heads[COLUMN_ARMY], TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderArmy", L"Army"));
	setText(s_heads[COLUMN_KILLS], TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderKills", L"Kills"));
	setText(s_heads[COLUMN_SCORE], TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderScore", L"Score"));
	setText(s_heads[COLUMN_COUNT], TheGameText->FETCH_OR_SUBSTITUTE("GUI:SendCash", L"Send cash to ally"));

	const Int fontHeight = s_title->getFont()->height;
	s_pad = fontHeight / 2;
	s_lineHeight = fontHeight + s_pad / 2;

	for (column = 0; column < COLUMN_COUNT; ++column)
		s_columnWidth[column] = s_heads[column]->getWidth();

	for (row = 0; row < s_rowCount; ++row)
	{
		const BoardRow &data = s_rows[row];
		const GameSlot *slot = TheGameInfo->getConstSlot(data.slotIndex);

		setText(s_cells[row][COLUMN_RANK], formatNumber(row + 1));
		setText(s_cells[row][COLUMN_NAME], data.player->getPlayerDisplayName());
		setText(s_cells[row][COLUMN_ARMY], data.isDefeated ? TheGameText->FETCH_OR_SUBSTITUTE("GUI:CommanderDefeated", L"defeated") :
			slot->getApparentPlayerTemplateDisplayName());
		setText(s_cells[row][COLUMN_KILLS], formatNumber(data.kills));
		setText(s_cells[row][COLUMN_SCORE], formatNumber(data.score));

		for (column = 0; column < COLUMN_COUNT; ++column)
			s_columnWidth[column] = std::max(s_columnWidth[column], s_cells[row][column]->getWidth());
	}

	Int x = s_pad;
	for (column = 0; column < COLUMN_COUNT; ++column)
	{
		s_columnX[column] = x;
		x += s_columnWidth[column] + s_pad + s_pad / 2;
	}

	if (s_hasAlly)
	{
		s_giftWidth = 0;
		for (gift = 0; gift < GIFT_COUNT; ++gift)
		{
			UnicodeString label(L"$");
			label.concat(formatNumber(s_giftAmounts[gift]));
			setText(s_gifts[gift], label);
			s_giftWidth = std::max(s_giftWidth, s_gifts[gift]->getWidth());
		}
		s_giftWidth = std::max(s_giftWidth + s_pad, (s_heads[COLUMN_COUNT]->getWidth() - (GIFT_COUNT - 1) * (s_pad / 2)) / GIFT_COUNT + 1);

		for (gift = 0; gift < GIFT_COUNT; ++gift)
		{
			s_giftX[gift] = x;
			x += s_giftWidth + s_pad / 2;
		}
	}

	s_width = x + s_pad / 2;
	s_height = s_lineHeight * (2 + s_rowCount) + s_pad / 2;	// title, heads and players
}

//-------------------------------------------------------------------------------------------------
/** What is at this place of the screen? */
//-------------------------------------------------------------------------------------------------
static Int hitTest(GameWindow *window, Int screenX, Int screenY)
{
	Int x, y;
	window->winGetScreenPosition(&x, &y);
	x = screenX - x;
	y = screenY - y;

	if (x < 0 || y < 0 || x >= s_width || y >= s_height)
		return HIT_NOTHING;

	if (y < s_lineHeight)
		return HIT_TITLE;

	if (s_view != BOARD_FULL || !s_hasAlly)
		return HIT_NOTHING;

	const Int row = y / s_lineHeight - 2;
	if (row < 0 || row >= s_rowCount || !s_rows[row].canReceive)
		return HIT_NOTHING;

	for (Int gift = 0; gift < GIFT_COUNT; ++gift)
	{
		if (x >= s_giftX[gift] && x < s_giftX[gift] + s_giftWidth)
			return row * GIFT_COUNT + gift;
	}

	return HIT_NOTHING;
}

//-------------------------------------------------------------------------------------------------
/** The rows and the layout of the old view do not fit the new one, so they are made again before the next draw. */
//-------------------------------------------------------------------------------------------------
static void setView(BoardView view)
{
	s_view = view;
	s_pressed = HIT_NOTHING;
	s_rowCount = 0;
}

//-------------------------------------------------------------------------------------------------
static Bool canAfford(Int gift)
{
	return ThePlayerList->getLocalPlayer()->getMoney()->countMoney() >= (UnsignedInt)s_giftAmounts[gift];
}

//-------------------------------------------------------------------------------------------------
static void playClick()
{
	AudioEventRTS click("GUIClick");
	TheAudio->addAudioEvent(&click);
}

//-------------------------------------------------------------------------------------------------
/** The triangle at the right end of the title */
//-------------------------------------------------------------------------------------------------
static void drawArrow(Int x, Int y, Int size, Bool isUp, Color color)
{
	const Int rows = size / 2;
	for (Int i = 0; i < rows; ++i)
	{
		const Int half = isUp ? i : rows - 1 - i;
		TheDisplay->drawFillRect(x + rows - 1 - half, y + i, half * 2 + 1, 1, color);
	}
}

//-------------------------------------------------------------------------------------------------
static void drawBoard(GameWindow *window, WinInstanceData *instData)
{
	if (!isBoardAvailable() || !s_title || s_rowCount == 0)
		return;

	const Color back = GameMakeColor(0, 0, 0, 170);
	const Color titleBack = GameMakeColor(52, 40, 20, 200);
	const Color border = GameMakeColor(150, 118, 62, 220);
	const Color gold = GameMakeColor(255, 204, 64, 255);
	const Color white = GameMakeColor(255, 255, 255, 255);
	const Color grey = GameMakeColor(150, 150, 150, 255);
	const Color drop = GameMakeColor(0, 0, 0, 255);

	Int left, top;
	window->winGetScreenPosition(&left, &top);

	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	const Int hot = hitTest(window, mouse.x, mouse.y);
	const Int textOffset = (s_lineHeight - s_title->getFont()->height) / 2;
	const Int arrowSize = s_title->getFont()->height * 2 / 3;

	TheDisplay->drawFillRect(left, top, s_width, s_height, back);
	TheDisplay->drawFillRect(left, top, s_width, s_lineHeight, titleBack);
	TheDisplay->drawOpenRect(left, top, s_width, s_height, 1.0f, border);
	s_title->draw(left + s_pad, top + textOffset, gold, drop);
	drawArrow(left + s_width - s_pad - arrowSize, top + (s_lineHeight - arrowSize / 2) / 2, arrowSize, s_view == BOARD_FULL,
		hot == HIT_TITLE ? white : gold);

	if (s_view != BOARD_FULL)
	{
		s_cells[0][COLUMN_NAME]->draw(left + s_columnX[COLUMN_NAME], top + textOffset, getNameColor(s_rows[0].player), drop);
		s_cells[0][COLUMN_SCORE]->draw(left + s_columnX[COLUMN_SCORE], top + textOffset, white, drop);
		return;
	}

	Int y = top + s_lineHeight;
	Int column;
	for (column = 0; column < COLUMN_COUNT; ++column)
	{
		// numbers end at the right side of their column
		const Int shift = column >= COLUMN_KILLS ? s_columnWidth[column] - s_heads[column]->getWidth() : 0;
		s_heads[column]->draw(left + s_columnX[column] + shift, y + textOffset, grey, drop);
	}
	if (s_hasAlly)
		s_heads[COLUMN_COUNT]->draw(left + s_giftX[0], y + textOffset, grey, drop);

	for (Int row = 0; row < s_rowCount; ++row)
	{
		const BoardRow &data = s_rows[row];
		y += s_lineHeight;

		if (data.player->isLocalPlayer())
			TheDisplay->drawFillRect(left + 1, y, s_width - 2, s_lineHeight, GameMakeColor(255, 255, 255, 28));

		for (column = 0; column < COLUMN_COUNT; ++column)
		{
			const Int shift = column >= COLUMN_KILLS ? s_columnWidth[column] - s_cells[row][column]->getWidth() : 0;
			Color color = white;
			if (data.isDefeated)
				color = grey;
			else if (column == COLUMN_NAME)
				color = getNameColor(data.player);
			else if (column == COLUMN_RANK && row == 0)
				color = gold;
			s_cells[row][column]->draw(left + s_columnX[column] + shift, y + textOffset, color, drop);
		}

		if (!data.canReceive)
			continue;

		for (Int gift = 0; gift < GIFT_COUNT; ++gift)
		{
			const Int hit = row * GIFT_COUNT + gift;
			const Bool enabled = canAfford(gift);
			const Int x = left + s_giftX[gift];

			Color fill = GameMakeColor(30, 30, 30, 200);
			if (enabled)
				fill = hot != hit ? GameMakeColor(24, 70, 24, 220) : s_pressed == hit ? GameMakeColor(16, 48, 16, 255) : GameMakeColor(44, 120, 44, 240);

			TheDisplay->drawFillRect(x, y + 1, s_giftWidth, s_lineHeight - 2, fill);
			TheDisplay->drawOpenRect(x, y + 1, s_giftWidth, s_lineHeight - 2, 1.0f, enabled ? border : GameMakeColor(70, 70, 70, 220));
			s_gifts[gift]->draw(x + (s_giftWidth - s_gifts[gift]->getWidth()) / 2, y + textOffset, enabled ? white : grey, drop);
		}
	}
}

//-------------------------------------------------------------------------------------------------
static WindowMsgHandledType boardInput(GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2)
{
	const Int x = LOLONGTOSHORT(mData1);
	const Int y = HILONGTOSHORT(mData1);

	switch (msg)
	{
		case GWM_LEFT_DOWN:
			s_pressed = hitTest(window, x, y);
			return MSG_HANDLED;	// the click belongs to the board, not to the map under it

		case GWM_LEFT_UP:
		{
			// A drag over the map that ends here was not meant for the board.
			const Int pressed = s_pressed;
			s_pressed = HIT_NOTHING;
			if (pressed == HIT_NOTHING || pressed != hitTest(window, x, y))
				return MSG_IGNORED;

			if (pressed == HIT_TITLE)
			{
				playClick();
				setView(s_view == BOARD_FULL ? BOARD_LINE : BOARD_FULL);
			}
			else if (canAfford(pressed % GIFT_COUNT))
			{
				playClick();
				GameMessage *order = TheMessageStream->appendMessage(GameMessage::MSG_GIVE_CASH_TO_ALLY);
				order->appendIntegerArgument(s_rows[pressed / GIFT_COUNT].player->getPlayerIndex());
				order->appendIntegerArgument(s_giftAmounts[pressed % GIFT_COUNT]);
			}
			return MSG_HANDLED;
		}

		case GWM_RIGHT_DOWN:
			return MSG_HANDLED;

		default:
			return MSG_IGNORED;
	}
}

//-------------------------------------------------------------------------------------------------
static WindowMsgHandledType boardSystem(GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2)
{
	// never take the keyboard
	if (msg == GWM_INPUT_FOCUS)
	{
		if (mData1 == TRUE)
			*(Bool *)mData2 = FALSE;
		return MSG_HANDLED;
	}

	return MSG_IGNORED;
}

//-------------------------------------------------------------------------------------------------
void UpdateCommanderBoard()
{
	GameWindow *window = findBoard();

	if (s_view == BOARD_HIDDEN || !isBoardAvailable())
	{
		if (window && !window->winIsHidden())
			window->winHide(TRUE);
		s_rowCount = 0;
		return;
	}

	// A button that is let go outside of the board does not tell the board about it.
	if (s_pressed != HIT_NOTHING && TheWindowManager->winGetGrabWindow() != window)
		s_pressed = HIT_NOTHING;

	// The order of the rows must not change between the press and the release of a button.
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (s_rowCount == 0 || (s_pressed == HIT_NOTHING && (frame >= s_refreshFrame || frame + BOARD_REFRESH_FRAMES < s_refreshFrame)))
	{
		collectRows();
		s_refreshFrame = frame + BOARD_REFRESH_FRAMES;

		if (s_rowCount > 0)
		{
			if (s_view == BOARD_FULL)
				layoutFull();
			else
				layoutLine();
		}
	}

	if (s_rowCount == 0)
	{
		if (window && !window->winIsHidden())
			window->winHide(TRUE);
		return;
	}

	if (!window)
	{
		s_pressed = HIT_NOTHING;
		window = TheWindowManager->winCreate(nullptr, WIN_STATUS_ENABLED | WIN_STATUS_NO_FOCUS, 0, 0, s_width, s_height, boardSystem);
		if (!window)
			return;
		window->winSetWindowId(getBoardId());
		window->winSetInputFunc(boardInput);
		window->winSetDrawFunc(drawBoard);
	}

	const Int newX = ((Int)TheDisplay->getWidth() - s_width) / 2;
	const Int newY = s_pad / 2;
	Int x, y, width, height;
	window->winGetPosition(&x, &y);
	window->winGetSize(&width, &height);
	if (width != s_width || height != s_height)
		window->winSetSize(s_width, s_height);
	if (x != newX || y != newY)
		window->winSetPosition(newX, newY);
	if (window->winIsHidden())
		window->winHide(FALSE);
}

//-------------------------------------------------------------------------------------------------
void ToggleCommanderBoard()
{
	setView((BoardView)((s_view + 1) % BOARD_VIEW_COUNT));
}

//-------------------------------------------------------------------------------------------------
void FreeCommanderBoard()
{
	Int i, j;

	freeText(s_title);
	for (i = 0; i < ARRAY_SIZE(s_heads); ++i)
		freeText(s_heads[i]);
	for (i = 0; i < MAX_SLOTS; ++i)
	{
		for (j = 0; j < COLUMN_COUNT; ++j)
			freeText(s_cells[i][j]);
	}
	for (i = 0; i < GIFT_COUNT; ++i)
		freeText(s_gifts[i]);

	s_rowCount = 0;
}
