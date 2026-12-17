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

#ifndef AUTO_MAP_H
#define AUTO_MAP_H

#include <string>

class Context;

// Read <data root>/server.json and enable auto_map mode when it contains a
// valid "auto_map" object with "map_size" and "create_map_script".
void auto_map_init();
bool auto_map_enabled();
int auto_map_get_map_size();

// Make sure the given map and its eight neighbours exist. Characters that
// are about to appear on (or move to) a new map must call this first.
// Does nothing when auto_map mode is disabled or the map name is not an
// auto-map name.
void auto_map_ensure(Context * context, const std::string & map);

#endif
