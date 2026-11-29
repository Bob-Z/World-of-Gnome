/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2017-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

#include "scr_login.h"

#include "Context.h"
#include "file.h"
#include "file_client.h"
#include "font.h"
#include "global.h"
#include "log.h"
#include "network_client.h"
#include "screen.h"
#include "syntax.h"
#include <atomic>
#include <memory>
#include <mutex>

static const constexpr int FONT_SIZE = 22;
static const constexpr int TITLE_FONT_SIZE = 30;
static const std::string FONT = "Ubuntu-C.ttf";
static const constexpr int MARGIN = 30;
static const constexpr Uint32 CURSOR_BLINK_MS = 500;

// Background colors for anim_create_color. The surface masks in sdl_item
// make the rendered result non-obvious; these values were chosen empirically
// to give readable dark boxes and a slightly brighter active field.
static const constexpr Uint32 BOX_COLOR = 0x40404040U;
static const constexpr Uint32 ACTIVE_BOX_COLOR = 0x40404080U;
static const constexpr Uint32 BUTTON_COLOR = 0x80404040U;

namespace
{
enum class Field
{
	SERVER, USER, PASSWORD, COUNT
};

enum class Status
{
	READY, CONNECTING, WAITING, FAILED
};

Field activeField = Field::SERVER;
std::string serverAddress;
std::string userName;
std::string password;
std::string characterToStart;
std::string errorMessage;
std::mutex errorMessageLock;

std::atomic<Status> status(Status::READY);
std::atomic<bool> loginOk(false);
std::atomic<bool> loginNok(false);

// GUI-thread only: the caret alternates on a timer. frame_start requests a
// recompose whenever the visibility flips so the screen shows the new state.
bool cursorVisible = true;
Uint32 lastCursorBlinkTick = 0;

// The TCP connection is opened once. After a rejected login the same socket
// is reused for the next LOGIN message.
bool socketOpen = false;

void set_error(const std::string & message)
{
	std::lock_guard<std::mutex> guard(errorMessageLock);
	errorMessage = message;
	status = Status::FAILED;
}

std::string get_error()
{
	std::lock_guard<std::mutex> guard(errorMessageLock);
	return errorMessage;
}

void clear_error()
{
	if (status.load() == Status::FAILED)
	{
		std::lock_guard<std::mutex> guard(errorMessageLock);
		errorMessage.clear();
		status = Status::READY;
	}
}

std::string * current_value()
{
	switch (activeField)
	{
	case Field::SERVER:
		return &serverAddress;
	case Field::USER:
		return &userName;
	case Field::PASSWORD:
		return &password;
	default:
		return nullptr;
	}
}

void submit()
{
	const Status current = status.load();
	if ((current == Status::CONNECTING) || (current == Status::WAITING))
	{
		return;
	}

	if ((serverAddress.empty() == true) || (userName.empty() == true))
	{
		set_error("Server and user are required.");
		screen_compose();
		return;
	}

	Context * context = context_get_player();
	if ((context == nullptr) || (context->getConnection() == nullptr))
	{
		set_error("No connection available.");
		screen_compose();
		return;
	}

	Connection * connection = context->getConnection();
	connection->setUserName(userName);

	if (socketOpen == false)
	{
		status = Status::CONNECTING;
		screen_compose();

		if (network_connect(*connection, serverAddress) == false)
		{
			set_error("Cannot connect to " + serverAddress + ". Check the server address and retry.");
			screen_compose();
			return;
		}
		socketOpen = true;
	}

	status = Status::WAITING;
	screen_compose();

	LOG_USER("Logging in as " + userName);
	network_login(*connection, userName, password);
}

std::string status_message()
{
	switch (status.load())
	{
	case Status::CONNECTING:
		return "Connecting to " + serverAddress + "...";
	case Status::WAITING:
		return "Logging in...";
	case Status::FAILED:
		return get_error();
	default:
		return "Login or Enter: connect - Tab/Up/Down: select field - Esc: quit";
	}
}

}

/*****************************************************************************/
void scr_login_init()
{
	activeField = Field::SERVER;
	status = Status::READY;
	loginOk = false;
	loginNok = false;
	cursorVisible = true;
	lastCursorBlinkTick = SDL_GetTicks();
	{
		std::lock_guard<std::mutex> guard(errorMessageLock);
		errorMessage.clear();
	}
}

/*****************************************************************************/
void scr_login_frame_start(Context * context)
{
	// Blink the caret on the active field. Compose runs only on demand, so
	// ask for a redraw whenever the visibility changes.
	const Uint32 now = SDL_GetTicks();
	if (now - lastCursorBlinkTick >= CURSOR_BLINK_MS)
	{
		cursorVisible = !cursorVisible;
		lastCursorBlinkTick = now;
		screen_compose();
	}

	// Login replies arrive on the network thread; apply them here, on the GUI
	// thread, so SDL and Lua are only ever touched from one thread.
	if (loginOk.exchange(false) == true)
	{
		status = Status::READY;
		loginNok = false;
		if (characterToStart.empty() == false)
		{
			LOG_USER("Starting with character " + characterToStart);
			context->setId(characterToStart);
			context->setInGame(true);
			file_request_from_network(*context->getConnection(), CHARACTER_TABLE,
					characterToStart);
			screen_set_screen(Screen::PLAY);
		}
		else
		{
			screen_set_screen(Screen::SELECT);
		}
		// Request the character list from the GUI thread, after the screen
		// switch, so the reply cannot race with scr_select_init().
		network_request_user_character_list(*context->getConnection());
		LOG("Character list requested");
		return;
	}

	if (loginNok.exchange(false) == true)
	{
		{
			std::lock_guard<std::mutex> guard(errorMessageLock);
			if (errorMessage.empty() == true)
			{
				errorMessage = "Login failed: check user and password (case sensitive).";
			}
		}
		status = Status::FAILED;
		// Let the user retry immediately: focus and clear the password.
		activeField = Field::PASSWORD;
		password.clear();
		screen_compose();
	}
}

/*****************************************************************************/
void scr_login_set_credentials(const std::string & ip, const std::string & user,
		const std::string & passwordFromCmdLine)
{
	serverAddress = ip;
	userName = user;
	password = passwordFromCmdLine;
}

/*****************************************************************************/
void scr_login_set_character(const std::string & character)
{
	characterToStart = character;
}

/*****************************************************************************/
void scr_login_login_ok()
{
	loginOk = true;
}

/*****************************************************************************/
void scr_login_login_nok()
{
	loginNok = true;
}

/*****************************************************************************/
void scr_login_login_error(const std::string & message)
{
	set_error(message);
	loginNok = true;
}

/*****************************************************************************/
bool scr_login_handle_event(const SDL_Event * event)
{
	if ((event->type != SDL_KEYDOWN) || (event->key.repeat != 0))
	{
		return false;
	}

	const SDL_Keycode key = event->key.keysym.sym;
	const SDL_Scancode scancode = event->key.keysym.scancode;
	const int fieldCount = static_cast<int>(Field::COUNT);

	if ((key == SDLK_ESCAPE) || (scancode == SDL_SCANCODE_ESCAPE))
	{
		screen_quit();
		return false;
	}

	const bool isTab = (key == SDLK_TAB) || (scancode == SDL_SCANCODE_TAB);
	const Uint8 * keystate = SDL_GetKeyboardState(nullptr);
	const bool shiftPressed = (keystate != nullptr)
			&& ((keystate[SDL_SCANCODE_LSHIFT] != 0) || (keystate[SDL_SCANCODE_RSHIFT] != 0));
	const bool backward = (key == SDLK_UP) || (scancode == SDL_SCANCODE_UP)
			|| (isTab && shiftPressed);
	const bool forward = (key == SDLK_DOWN) || (scancode == SDL_SCANCODE_DOWN)
			|| (isTab && shiftPressed == false);

	if (forward == true || backward == true)
	{
		const int step = (backward == true) ? (fieldCount - 1) : 1;
		activeField = static_cast<Field>(
				(static_cast<int>(activeField) + step) % fieldCount);
		return true;
	}

	if ((key == SDLK_RETURN) || (key == SDLK_KP_ENTER)
			|| (scancode == SDL_SCANCODE_RETURN)
			|| (scancode == SDL_SCANCODE_KP_ENTER))
	{
		submit();
		return true;
	}

	std::string * value = current_value();
	if (value == nullptr)
	{
		return false;
	}

	bool changed = false;
	if ((key == SDLK_BACKSPACE) || (scancode == SDL_SCANCODE_BACKSPACE))
	{
		if (value->empty() == false)
		{
			value->pop_back();
			changed = true;
		}
	}
	else if ((key >= SDLK_SPACE) && (key <= 0x7e))
	{
		value->push_back(static_cast<char>(key));
		changed = true;
	}
	else if ((key == 0) && (scancode != SDL_SCANCODE_UNKNOWN))
	{
		// Headless test events may carry only a scancode (no video
		// subsystem => SDL_GetKeyFromScancode returns 0 for letters).
		// SDL reports scancode names in upper case ("A", "B", ...) and
		// single characters for digits, so normalize them here.
		const char * name = SDL_GetScancodeName(scancode);
		if ((name != nullptr) && (name[0] != '\0') && (name[1] == '\0'))
		{
			char c = name[0];
			if ((c >= 'A') && (c <= 'Z'))
			{
				c = static_cast<char>(c - 'A' + 'a');
			}
			if (((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')))
			{
				value->push_back(c);
				changed = true;
			}
		}
	}

	if (changed == true)
	{
		clear_error();
	}
	return changed;
}

/*****************************************************************************/
void scr_login_compose(Context * context, ItemArray & itemArray)
{
	static TTF_Font * font = nullptr;
	static TTF_Font * titleFont = nullptr;

	if (font == nullptr)
	{
		font = font_get(context, FONT, FONT_SIZE);
	}
	if (titleFont == nullptr)
	{
		titleFont = font_get(context, FONT, TITLE_FONT_SIZE);
	}

	int sw = 0;
	int sh = 0;
	sdl_get_output_size(&sw, &sh);

	int w = 0;
	int h = 0;
	sdl_get_string_size(font, "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXX", &w, &h);
	const int boxWidth = w;
	const int boxHeight = h + 12;
	const int rowHeight = boxHeight + 18;

	const int centerX = sw / 2;
	int startY = sh / 3;
	if (startY < MARGIN)
	{
		startY = MARGIN;
	}

	auto addText = [&](const std::string & text, TTF_Font * textFont, int x, int y)
	{
		auto owner = std::make_unique<SdlItem>();
		SdlItem * item = owner.get();
		itemArray.push_back(std::move(owner));
		item->setOverlay(true);
		item->setFont(textFont);
		item->setText(text);
		item->setPos(x, y);
		return item;
	};

	const std::string title = "World of Gnome - Login";
	int titleWidth = 0;
	int titleHeight = 0;
	sdl_get_string_size(titleFont, title, &titleWidth, &titleHeight);
	addText(title, titleFont, centerX - titleWidth / 2, startY - titleHeight - MARGIN);

	const std::string labels[] = { "Server :", "User :", "Password :" };
	for (int i = 0; i < static_cast<int>(Field::COUNT); i++)
	{
		const int y = startY + i * rowHeight;

		int labelWidth = 0;
		int labelHeight = 0;
		sdl_get_string_size(font, labels[i], &labelWidth, &labelHeight);
		addText(labels[i], font, centerX - boxWidth / 2 - labelWidth - 12, y);

		std::string displayText;
		if (static_cast<Field>(i) == Field::PASSWORD)
		{
			displayText = std::string(password.size(), '*');
		}
		else if (static_cast<Field>(i) == Field::SERVER)
		{
			displayText = serverAddress;
		}
		else
		{
			displayText = userName;
		}

		auto boxOwner = std::make_unique<SdlItem>();
		SdlItem * box = boxOwner.get();
		itemArray.push_back(std::move(boxOwner));
		box->setOverlay(true);
		box->setFont(font);
		box->setBackGroudColor(activeField == static_cast<Field>(i) ? ACTIVE_BOX_COLOR : BOX_COLOR);
		box->setText(displayText);

		const int boxX = centerX - boxWidth / 2;
		box->setPos(boxX, y);
		box->setShape(boxWidth, boxHeight);
		box->setClickLeftCb([i]()
		{
			activeField = static_cast<Field>(i);
			screen_compose();
		});

		// Blinking caret at the end of the active field's text. Using a
		// glyph keeps it aligned with the text and visible on any box color.
		if ((activeField == static_cast<Field>(i)) && (cursorVisible == true))
		{
			int textWidth = 0;
			int textHeight = 0;
			sdl_get_string_size(font, displayText, &textWidth, &textHeight);
			addText("|", font, boxX + textWidth + 1, y);
		}
	}

	const int buttonY = startY + static_cast<int>(Field::COUNT) * rowHeight + MARGIN / 2;
	auto addButton = [&](const std::string & text, int x, const std::function<void()> & callback)
	{
		auto owner = std::make_unique<SdlItem>();
		SdlItem * button = owner.get();
		itemArray.push_back(std::move(owner));

		int buttonWidth = 0;
		int buttonHeight = 0;
		sdl_get_string_size(font, text, &buttonWidth, &buttonHeight);
		buttonWidth += 30;
		buttonHeight += 16;

		button->setOverlay(true);
		button->setFont(font);
		button->setText(text);
		button->setBackGroudColor(BUTTON_COLOR);
		button->setPos(x, buttonY);
		button->setShape(buttonWidth, buttonHeight);
		button->setClickLeftCb(callback);
		return button;
	};

	int loginWidth = 0;
	int dummyHeight = 0;
	sdl_get_string_size(font, "Login", &loginWidth, &dummyHeight);
	loginWidth += 30;
	int quitWidth = 0;
	sdl_get_string_size(font, "Quit", &quitWidth, &dummyHeight);
	quitWidth += 30;
	const int buttonGap = 20;
	const int buttonsWidth = loginWidth + buttonGap + quitWidth;

	addButton("Login", centerX - buttonsWidth / 2, []()
	{	submit();});
	addButton("Quit", centerX - buttonsWidth / 2 + loginWidth + buttonGap, []()
	{	screen_quit();});

	const std::string message = status_message();
	int messageWidth = 0;
	int messageHeight = 0;
	sdl_get_string_size(font, message, &messageWidth, &messageHeight);
	addText(message, font, centerX - messageWidth / 2,
			buttonY + dummyHeight + 16 + MARGIN);
}
