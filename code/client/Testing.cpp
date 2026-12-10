/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.
 */

#include <Testing.h>
#include <SDL.h>
#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace
{
bool dumpEnabled = false;
bool headlessEnabled = false;
bool eventsEnabled = false;

std::mutex logMutex;

std::deque<SDL_Event> eventQueue;
bool eventsStarted = false;
bool quitQueued = false;

std::ofstream recordStream;
Uint32 lastRecordTick = 0;
bool hasRecordedEvent = false;

std::vector<std::string> splitWords(const std::string &line)
{
	std::istringstream in(line);
	std::vector<std::string> words;
	std::string word;
	while (in >> word)
	{
		words.push_back(word);
	}
	return words;
}

int parseInt(const std::string &word, int defaultValue)
{
	try
	{
		return std::stoi(word);
	}
	catch (...)
	{
		return defaultValue;
	}
}

SDL_Scancode parseScancode(const std::string &word)
{
	// Numeric scancodes are accepted as-is, otherwise ask SDL to resolve
	// names such as "escape", "space" or "a".
	bool numeric = !word.empty();
	for (char c : word)
	{
		if ((c < '0') || (c > '9'))
		{
			numeric = false;
			break;
		}
	}
	if (numeric == true)
	{
		return static_cast<SDL_Scancode>(parseInt(word, SDL_SCANCODE_UNKNOWN));
	}
	return SDL_GetScancodeFromName(word.c_str());
}

void queueMouseMotion(int x, int y)
{
	SDL_Event event = {};
	event.type = SDL_MOUSEMOTION;
	event.motion.x = x;
	event.motion.y = y;
	event.motion.timestamp = SDL_GetTicks();
	eventQueue.push_back(event);
}

// Returns true when the caller should stop reading more input before
// returning from testing_poll_event (event queued, or wait yielded).
bool queueLine(const std::string &line)
{
	std::vector<std::string> words = splitWords(line);
	if (words.empty())
	{
		return false;
	}

	const std::string &command = words[0];
	if (command == "mouse_move")
	{
		if (words.size() >= 3)
		{
			queueMouseMotion(parseInt(words[1], 0), parseInt(words[2], 0));
		}
	}
	else if ((command == "mouse_down") || (command == "mouse_up"))
	{
		if (words.size() >= 4)
		{
			int button = parseInt(words[1], SDL_BUTTON_LEFT);
			int x = parseInt(words[2], 0);
			int y = parseInt(words[3], 0);

			// sdl_item hit-tests with the last motion coordinates, so emit
			// a motion event before every button event.
			queueMouseMotion(x, y);

			SDL_Event event = {};
			event.type = (command == "mouse_down") ? SDL_MOUSEBUTTONDOWN
					: SDL_MOUSEBUTTONUP;
			event.button.button = static_cast<Uint8>(button);
			event.button.x = x;
			event.button.y = y;
			event.button.clicks = 1;
			event.button.state = (command == "mouse_down") ? SDL_PRESSED
					: SDL_RELEASED;
			event.button.timestamp = SDL_GetTicks();
			eventQueue.push_back(event);
		}
	}
	else if ((command == "key_down") || (command == "key_up"))
	{
		if (words.size() >= 2)
		{
			SDL_Scancode scancode = parseScancode(words[1]);
			SDL_Event event = {};
			event.type = (command == "key_down") ? SDL_KEYDOWN : SDL_KEYUP;
			event.key.repeat = 0;
			event.key.keysym.scancode = scancode;
			event.key.keysym.sym = SDL_GetKeyFromScancode(scancode);
			event.key.timestamp = SDL_GetTicks();
			eventQueue.push_back(event);
		}
	}
	else if (command == "wait")
	{
		if (words.size() >= 2)
		{
			SDL_Delay(static_cast<Uint32>(parseInt(words[1], 0)));
		}
		return true;
	}
	else if ((command == "wheel_up") || (command == "wheel_down"))
	{
		if (words.size() >= 3)
		{
			int x = parseInt(words[1], 0);
			int y = parseInt(words[2], 0);

			// sdl_item hit-tests with the last motion coordinates, so emit
			// a motion event before every wheel event.
			queueMouseMotion(x, y);

			SDL_Event event = {};
			event.type = SDL_MOUSEWHEEL;
			event.wheel.y = (command == "wheel_up") ? 1 : -1;
			event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
			event.wheel.timestamp = SDL_GetTicks();
			eventQueue.push_back(event);
		}
	}
	else if (command == "quit")
	{
		quitQueued = true;
		SDL_Event event = {};
		event.type = SDL_QUIT;
		eventQueue.push_back(event);
	}
	else if (command[0] != '#')
	{
		testing_log("unknown event command: " + line);
	}
	return false;
}
}

/*****************************************************************************/
void testing_set_record_file(const std::string & path)
{
	if (path.empty() == true)
	{
		return;
	}

	recordStream.open(path, std::ios::out | std::ios::trunc);
	if (recordStream.is_open() == false)
	{
		testing_log("Cannot open input recording file " + path);
		return;
	}
	recordStream << "# wog_client input recording; replay with: wog_client -H -E < this_file\n";
	recordStream.flush();
	lastRecordTick = SDL_GetTicks();
	hasRecordedEvent = false;
	testing_log("Recording input to " + path);
}

/*****************************************************************************/
bool testing_record_enabled()
{
	return recordStream.is_open();
}

/*****************************************************************************/
static void record_line(const std::string & line)
{
	if (recordStream.is_open() == true)
	{
		recordStream << line << '\n';
	}
}

/*****************************************************************************/
void testing_record_event(const void * voidEvent)
{
	if (recordStream.is_open() == false)
	{
		return;
	}

	const SDL_Event * event = static_cast<const SDL_Event *>(voidEvent);
	if (event == nullptr)
	{
		return;
	}

	std::string line;
	switch (event->type)
	{
	case SDL_MOUSEMOTION:
		line = "mouse_move " + std::to_string(event->motion.x) + " "
				+ std::to_string(event->motion.y);
		break;
	case SDL_MOUSEBUTTONDOWN:
	case SDL_MOUSEBUTTONUP:
		line = std::string(event->type == SDL_MOUSEBUTTONDOWN ? "mouse_down " : "mouse_up ")
				+ std::to_string(static_cast<int>(event->button.button)) + " "
				+ std::to_string(event->button.x) + " "
				+ std::to_string(event->button.y);
		break;
	case SDL_KEYDOWN:
	case SDL_KEYUP:
	{
		const char * name = SDL_GetScancodeName(event->key.keysym.scancode);
		std::string scancode = (name != nullptr && name[0] != '\0')
				? std::string(name) : std::to_string(static_cast<int>(event->key.keysym.scancode));
		line = std::string(event->type == SDL_KEYDOWN ? "key_down " : "key_up ") + scancode;
		break;
	}
	case SDL_QUIT:
		line = "quit";
		break;
	default:
		// Events with no representation in the -E syntax (window events,
		// etc.) are not recorded.
		return;
	}

	// Preserve the delay between events so playback follows the same timing.
	const Uint32 now = SDL_GetTicks();
	if (hasRecordedEvent == true)
	{
		const Uint32 delta = now - lastRecordTick;
		if (delta >= 10)
		{
			record_line("wait " + std::to_string(delta));
		}
	}
	lastRecordTick = now;
	hasRecordedEvent = true;

	record_line(line);
	recordStream.flush();
}

/*****************************************************************************/
bool testing_dump_enabled()
{
	return dumpEnabled;
}

bool testing_headless_enabled()
{
	return headlessEnabled;
}

bool testing_events_enabled()
{
	return eventsEnabled;
}

void testing_init(bool isDumpEnabled, bool isHeadlessEnabled,
		bool isEventsEnabled)
{
	dumpEnabled = isDumpEnabled;
	headlessEnabled = isHeadlessEnabled;
	eventsEnabled = isEventsEnabled;

	if (headlessEnabled == true)
	{
		// Timers and the keyboard state table are still provided by SDL;
		// only video/audio/font rendering is replaced by stubs. With real
		// SDL calls enabled, main() performs the full sdl_init(screen_sdl_context()) instead.
		SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS);
	}

	testing_log("started (events from "
			+ std::string(eventsEnabled ? "stdin" : "SDL")
			+ ", dump " + std::string(dumpEnabled ? "on" : "off")
			+ ", headless " + std::string(headlessEnabled ? "on" : "off") + ")");
}

void testing_log(const std::string &message)
{
	const auto now = std::chrono::system_clock::now();
	const std::time_t time = std::chrono::system_clock::to_time_t(now);
	const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
			now.time_since_epoch()).count() % 1000;

	std::tm localTime = {};
	localtime_r(&time, &localTime);

	std::ostringstream timestamp;
	timestamp << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S")
			<< '.' << std::setfill('0') << std::setw(3) << milliseconds;

	std::lock_guard<std::mutex> guard(logMutex);
	std::cout << '[' << timestamp.str() << "] [headless] " << message
			<< std::endl;
}

int testing_poll_event(void *voidEvent)
{
	SDL_Event *event = static_cast<SDL_Event*>(voidEvent);

	if (eventsStarted == false)
	{
		eventsStarted = true;
		SDL_Event enter = {};
		enter.type = SDL_WINDOWEVENT;
		enter.window.event = SDL_WINDOWEVENT_ENTER;
		eventQueue.push_back(enter);
	}

	if (eventQueue.empty() == true)
	{
		std::string line;
		bool yielded = false;
		while ((eventQueue.empty() == true)
				&& static_cast<bool>(std::getline(std::cin, line)))
		{
			if (queueLine(line) == true)
			{
				yielded = true;
				break;
			}
		}

		if ((eventQueue.empty() == true) && (quitQueued == false) && (yielded == false))
		{
			quitQueued = true;
			SDL_Event quit = {};
			quit.type = SDL_QUIT;
			eventQueue.push_back(quit);
		}
	}

	if (eventQueue.empty() == true)
	{
		return 0;
	}

	*event = eventQueue.front();
	eventQueue.pop_front();
	return 1;
}
