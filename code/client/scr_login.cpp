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

#include "const.h"
#include "Context.h"
#include "file.h"
#include "file_client.h"
#include "font.h"
#include "global.h"
#include "log.h"
#include "network_client.h"
#include "reader.h"
#include "screen.h"
#include "syntax.h"
#include "ui_items.h"
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <mutex>

extern std::string base_directory;

static const constexpr int MARGIN = 30;
static const constexpr Uint32 CURSOR_BLINK_MS = 500;
static const Uint32 SPLASH_SCROLL_PERIOD_MS = 20000;
static const std::string SPLASH_FILE = "splash.jpg";
static const std::string LOGIN_FAILED_MESSAGE = "Login failed: check user and password (case sensitive).";

// Background colors for anim_create_color. The surface masks in sdl_item
// make the rendered result non-obvious; these values were chosen empirically
// to give readable dark boxes and a slightly brighter active field.
static const constexpr Uint32 BOX_COLOR = 0x40404040U;
static const constexpr Uint32 ACTIVE_BOX_COLOR = 0x40404080U;

namespace
{
enum class Field
{
	SERVER, PORT, USER, PASSWORD, COUNT
};

enum class Status
{
	READY, CONNECTING, WAITING, FAILED
};

Field activeField = Field::SERVER;
std::string serverAddress;
std::string serverPort = std::to_string(PORT);
std::string userName;
std::string password;
std::string characterToStart;
std::string errorMessage;
std::mutex errorMessageLock;

std::atomic<Status> status(Status::READY);
std::atomic<bool> loginOk(false);
std::atomic<bool> loginNok(false);

bool autoLoginRequested = false;
bool autoLoginDone = false;

// GUI-thread only: the caret alternates on a timer. frame_start requests a
// recompose whenever the visibility flips so the screen shows the new state.
bool cursorVisible = true;
Uint32 lastCursorBlinkTick = 0;

// The TCP connection is opened once. After a rejected login the same socket
// is reused for the next LOGIN message.
bool socketOpen = false;

std::shared_ptr<SiAnim> splashAnim;
Uint32 splashStartTick = 0;

std::shared_ptr<SiAnim> load_splash()
{
	const std::string localPath = base_directory + "/" + SPLASH_FILE;
	if (std::filesystem::exists(localPath) == true)
	{
		auto anim = anim_load(screen_sdl_context(), localPath);
		if (anim != nullptr)
		{
			return std::shared_ptr<SiAnim>(std::move(anim));
		}
	}

	// A copy is bundled next to the binary at build time so the login screen
	// can show it before any server connection exists.
	char * basePath = SDL_GetBasePath();
	if (basePath != nullptr)
	{
		const std::string bundledPath = std::string(basePath) + SPLASH_FILE;
		SDL_free(basePath);

		if (std::filesystem::exists(bundledPath) == true)
		{
			auto anim = anim_load(screen_sdl_context(), bundledPath);
			if (anim != nullptr)
			{
				return std::shared_ptr<SiAnim>(std::move(anim));
			}
		}
	}

	return nullptr;
}

void get_splash_layout(const int sw, const int sh, int & outX, int & outY, double & outZoom)
{
	outZoom = 1.0;
	outX = 0;
	outY = 0;
	if (splashAnim == nullptr)
	{
		return;
	}

	const int iw = splashAnim->getWidth();
	const int ih = splashAnim->getHeight();
	if ((iw <= 0) || (ih <= 0) || (sw <= 0) || (sh <= 0))
	{
		return;
	}

	const double zoomX = static_cast<double>(sw) / static_cast<double>(iw);
	const double zoomY = static_cast<double>(sh) / static_cast<double>(ih);
	outZoom = (zoomX > zoomY) ? zoomX : zoomY;

	const int scaledW = static_cast<int>(static_cast<double>(iw) * outZoom);
	const int scaledH = static_cast<int>(static_cast<double>(ih) * outZoom);
	const int overflowX = scaledW - sw;
	const int overflowY = scaledH - sh;

	const Uint32 period = SPLASH_SCROLL_PERIOD_MS;
	const Uint32 cycle = period * 2U;
	double frac = 0.0;
	if ((cycle > 0U) && (splashStartTick != 0U))
	{
		const Uint32 t = (SDL_GetTicks() - splashStartTick) % cycle;
		if (t <= period)
		{
			frac = static_cast<double>(t) / static_cast<double>(period);
		}
		else
		{
			frac = static_cast<double>(cycle - t) / static_cast<double>(period);
		}
	}

	if ((overflowX >= overflowY) && (overflowX > 0))
	{
		outX = -static_cast<int>(static_cast<double>(overflowX) * frac);
		outY = -overflowY / 2;
	}
	else if ((overflowY > overflowX) && (overflowY > 0))
	{
		outX = -overflowX / 2;
		outY = -static_cast<int>(static_cast<double>(overflowY) * frac);
	}
	else
	{
		outX = -overflowX / 2;
		outY = -overflowY / 2;
	}
}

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
	case Field::PORT:
		return &serverPort;
	case Field::USER:
		return &userName;
	case Field::PASSWORD:
		return &password;
	default:
		return nullptr;
	}
}

static bool parse_port(const std::string & text, Uint16 & port)
{
	if (text.empty() == true)
	{
		return false;
	}
	for (const char c : text)
	{
		if (std::isdigit(static_cast<unsigned char>(c)) == false)
		{
			return false;
		}
	}

	char * end = nullptr;
	const unsigned long value = std::strtoul(text.c_str(), &end, 10);
	if ((end == text.c_str()) || (*end != '\0') || (value == 0) || (value > 65535))
	{
		return false;
	}

	port = static_cast<Uint16>(value);
	return true;
}

/**************************************
  Report a login error and refresh the screen
  **************************************/
static void fail(const std::string &message)
{
	set_error(message);
	screen_compose();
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
		fail("Server and user are required.");
		return;
	}

	Uint16 port = 0;
	if (parse_port(serverPort, port) == false)
	{
		fail("Port must be a number between 1 and 65535.");
		return;
	}

	Context * context = context_get_player();
	if ((context == nullptr) || (context->getConnection() == nullptr))
	{
		fail("No connection available.");
		return;
	}

	Connection * connection = context->getConnection();
	connection->setUserName(userName);

	if (socketOpen == false)
	{
		status = Status::CONNECTING;
		screen_compose();

		if (network_connect(*connection, serverAddress, port) == false)
		{
			fail("Cannot connect to " + serverAddress + ":" + std::to_string(port) + ". Check the server address and retry.");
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
	autoLoginDone = false;
	cursorVisible = true;
	lastCursorBlinkTick = SDL_GetTicks();
	splashStartTick = SDL_GetTicks();
	splashAnim = load_splash();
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

	// The splash background scrolls slowly, so keep recomposing while it is
	// displayed.
	if (splashAnim != nullptr)
	{
		screen_compose();
	}

	if ((autoLoginRequested == true) && (autoLoginDone == false))
	{
		autoLoginDone = true;
		submit();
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
				errorMessage = LOGIN_FAILED_MESSAGE;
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
void scr_login_set_credentials(const std::string & ip, const std::string & port,
		const std::string & user, const std::string & passwordFromCmdLine)
{
	serverAddress = ip;
	if (port.empty() == false)
	{
		serverPort = port;
	}
	userName = user;
	password = passwordFromCmdLine;
}

/*****************************************************************************/
void scr_login_set_character(const std::string & character)
{
	characterToStart = character;
}

/*****************************************************************************/
void scr_login_set_auto_login(bool enabled)
{
	autoLoginRequested = enabled;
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
		const char c = static_cast<char>(key);
		if ((activeField != Field::PORT) || std::isdigit(static_cast<unsigned char>(c)))
		{
			value->push_back(c);
			changed = true;
		}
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
			if ((activeField == Field::PORT))
			{
				if ((c >= '0') && (c <= '9'))
				{
					value->push_back(c);
					changed = true;
				}
			}
			else if (((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')))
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
	TTF_Font * font = font_get(context, WOG_FONT_FILE, WOG_LOGIN_FONT_SIZE);
	TTF_Font * titleFont = font_get(context, WOG_FONT_FILE, WOG_TITLE_FONT_SIZE);

	int sw = 0;
	int sh = 0;
	const SdlSize _sdlOutputSize_1 = sdl_get_output_size(screen_sdl_context());
	sw = _sdlOutputSize_1.w;
	sh = _sdlOutputSize_1.h;

	if (splashAnim != nullptr)
	{
		int sx = 0;
		int sy = 0;
		double zoom = 1.0;
		get_splash_layout(sw, sh, sx, sy, zoom);

		SdlItem * splash = &add_item(itemArray);
		splash->setOverlay(true);
		splash->setPos(sx, sy);
		splash->setZoomX(zoom);
		splash->setZoomY(zoom);
		splash->setAnim(splashAnim);
	}

	int w = 0;
	int h = 0;
	const SdlSize _sdlStringSize_1 = sdl_get_string_size(font, "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXX");
	w = _sdlStringSize_1.w;
	h = _sdlStringSize_1.h;
	const int boxWidth = w;
	const int boxHeight = h + 12;
	const int rowHeight = boxHeight + 18;

	const int centerX = sw / 2;
	int startY = sh / 3;
	if (startY < MARGIN)
	{
		startY = MARGIN;
	}

	const std::string title = "World of Gnome - Login";
	int titleWidth = 0;
	int titleHeight = 0;
	const SdlSize _sdlStringSize_2 = sdl_get_string_size(titleFont, title);
	titleWidth = _sdlStringSize_2.w;
	titleHeight = _sdlStringSize_2.h;
	add_text(itemArray, titleFont, title, centerX - titleWidth / 2, startY - titleHeight - MARGIN);

	const std::string labels[] = { "Server :", "Port :", "User :", "Password :" };
	for (int i = 0; i < static_cast<int>(Field::COUNT); i++)
	{
		const int y = startY + i * rowHeight;

		int labelWidth = 0;
		const SdlSize _sdlStringSize_3 = sdl_get_string_size(font, labels[i]);
		labelWidth = _sdlStringSize_3.w;
		add_text(itemArray, font, labels[i], centerX - boxWidth / 2 - labelWidth - 12, y);

		std::string displayText;
		if (static_cast<Field>(i) == Field::PASSWORD)
		{
			displayText = std::string(password.size(), '*');
		}
		else if (static_cast<Field>(i) == Field::SERVER)
		{
			displayText = serverAddress;
		}
		else if (static_cast<Field>(i) == Field::PORT)
		{
			displayText = serverPort;
		}
		else
		{
			displayText = userName;
		}

		SdlItem * box = &add_item(itemArray);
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
			const SdlSize _sdlStringSize_4 = sdl_get_string_size(font, displayText);
			textWidth = _sdlStringSize_4.w;
			add_text(itemArray, font, "|", boxX + textWidth + 1, y);
		}
	}

	const int buttonY = startY + static_cast<int>(Field::COUNT) * rowHeight + MARGIN / 2;

	int loginWidth = 0;
	int loginHeight = 0;
	const SdlSize _sdlStringSize_5 = sdl_get_string_size(font, "Login");
	loginWidth = _sdlStringSize_5.w;
	loginHeight = _sdlStringSize_5.h;
	loginWidth += 30;
	loginHeight += 16;
	int quitWidth = 0;
	int quitHeight = 0;
	const SdlSize _sdlStringSize_6 = sdl_get_string_size(font, "Quit");
	quitWidth = _sdlStringSize_6.w;
	quitHeight = _sdlStringSize_6.h;
	quitWidth += 30;
	quitHeight += 16;
	const int buttonGap = 20;
	const int buttonsWidth = loginWidth + buttonGap + quitWidth;

	add_button(itemArray, font, "Login", centerX - buttonsWidth / 2, buttonY,
			loginWidth, loginHeight, []()
	{	submit();});
	add_button(itemArray, font, "Quit", centerX - buttonsWidth / 2 + loginWidth + buttonGap,
			buttonY, quitWidth, quitHeight, []()
	{	screen_quit();});

	const std::string message = status_message();
	int messageWidth = 0;
	const SdlSize _sdlStringSize_7 = sdl_get_string_size(font, message);
	messageWidth = _sdlStringSize_7.w;
	add_text(itemArray, font, message, centerX - messageWidth / 2,
			buttonY + quitHeight + MARGIN);
}
