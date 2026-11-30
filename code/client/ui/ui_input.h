/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2020 carabobz@gmail.com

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

#ifndef WOG_UI_INPUT_H_
#define WOG_UI_INPUT_H_

#include <functional>

// Replace the previously registered callbacks before installing new ones.
void register_wheel_cbs(const std::function<void()> & onUp,
		const std::function<void()> & onDown);

// Escape quits, Left/Right navigate. onSelect is optional (Enter).
void register_navigation_keys(const std::function<void()> & onQuit,
		const std::function<void()> & onNext,
		const std::function<void()> & onPrev,
		const std::function<void()> & onSelect = nullptr);

#endif /* WOG_UI_INPUT_H_ */
