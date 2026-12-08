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

#ifndef SCR_LOGIN_H
#define SCR_LOGIN_H

#include "sdl.h"
#include <string>

class Context;

void scr_login_init();
void scr_login_frame_start(Context * context);
void scr_login_compose(Context * context, ItemArray & itemArray);

// Pre-fill the form with the command line options (-i, -o, -u, -p).
void scr_login_set_credentials(const std::string & ip, const std::string & port,
		const std::string & user, const std::string & password);

// Start this character directly once login succeeded (-c).
void scr_login_set_character(const std::string & character);

// Automatically submit the login form once when credentials are already provided.
void scr_login_set_auto_login(bool enabled);

// Keyboard events are handled by the login screen itself: the shared
// editable-item path only reacts to auto-repeat and cannot keep track of
// several fields. Returns true when the screen must be recomposed.
bool scr_login_handle_event(const SDL_Event * event);

// Called from the network receive thread when the server answers LOGIN,
// or when the follow-up data connection could not be opened.
void scr_login_login_ok();
void scr_login_login_nok();
void scr_login_login_error(const std::string & message);

#endif // SCR_LOGIN_H
