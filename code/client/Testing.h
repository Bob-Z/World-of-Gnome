/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.
 */

#ifndef TESTING_H
#define TESTING_H

#include <string>

/*
  Headless mode is the default: SDL's image/sound calls are replaced by
  stubs, and (when dumping is enabled) every replaced call is written to
  stdout.

  Three independent switches control this behaviour:

    dumpEnabled  - log every replaced SDL call to stdout
    realEnabled  - call the real SDL functions instead of the stubs
    eventsEnabled - feed synthetic SDL events read from stdin

  They can be combined: with dump and real enabled the real SDL calls are
  executed and dumped at the same time; with real and events enabled a real
  SDL session is driven from stdin. Without eventsEnabled, SDL_PollEvent
  uses the real SDL event queue.

  Input recording is independent of the three switches. With a recording
  file configured, every event returned by SDL_PollEvent is appended to it
  in the same format accepted by the eventsEnabled switch, so the session
  can be replayed with: wog_client -H -E < recording_file

  Events are read as one command per line (blank lines and # comments are
  ignored):

    mouse_move  <x> <y>
    mouse_down  <button> <x> <y>   # button: 1 = left, 3 = right
    mouse_up    <button> <x> <y>
    wheel_up    <x> <y>
    wheel_down  <x> <y>
    key_down    <scancode>         # SDL scancode number or name (escape, a, ...)
    key_up      <scancode>
    wait        <milliseconds>
    quit

  End of input generates a single SDL_QUIT event, so the client exits
  cleanly. A window-enter event is generated automatically at startup so
  mouse events are not ignored by sdl_item.
 */
void testing_init(bool dumpEnabled, bool realEnabled, bool eventsEnabled);
bool testing_dump_enabled();
bool testing_headless_enabled();
bool testing_events_enabled();
void testing_log(const std::string &message);
int testing_poll_event(void *event);

// Record the events returned by SDL_PollEvent into a file using the syntax
// consumed by -E. An empty path disables recording. Call testing_record_event
// for each event returned to the client.
void testing_set_record_file(const std::string & path);
bool testing_record_enabled();
void testing_record_event(const void * event);

#endif /* TESTING_H */
