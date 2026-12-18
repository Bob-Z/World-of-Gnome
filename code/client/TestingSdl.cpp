

/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.

 SDL/SDL_ttf/SDL_mixer replacements used in headless mode. Defining these
 symbols in the client executable interposes the calls made by libsdl_item
 and libcommon as well. Each call can be dumped independently of whether the
 real SDL function is executed, so both behaviours can be enabled at once.
 */

#include <SDL_mixer.h>
#include <SDL_ttf.h>
#include <cstdint>
#include <dlfcn.h>
#include<Testing.h>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
struct FakeTexture
{
	int w;
	int h;
};

struct FakeFont
{
	int size;
};

// The stubs below define all Mix_*/TTF_* symbols used by the client, so the
// linker would otherwise drop those libraries (--as-needed) and the real
// implementations could not be found via dlsym(RTLD_NEXT) in real mode.
extern "C" const SDL_version* Mix_Linked_Version(void);
extern "C" const SDL_version* TTF_Linked_Version(void);
[[maybe_unused]] const void *keepLibrariesLoaded[] = {
	reinterpret_cast<const void*>(&Mix_Linked_Version),
	reinterpret_cast<const void*>(&TTF_Linked_Version)
};

struct FakeSurface
{
	std::unique_ptr<SDL_Surface> surface;
	std::unique_ptr<Uint8[]> pixels;
};

std::mutex fakeMutex;
std::unordered_map<SDL_Texture*, std::unique_ptr<FakeTexture>> textures;
std::unordered_map<TTF_Font*, std::unique_ptr<FakeFont>> fonts;
std::unordered_map<SDL_Surface*, std::unique_ptr<FakeSurface>> surfaces;

SDL_Texture* fakeTexture(int w, int h)
{
	auto texture = std::make_unique<FakeTexture>();
	texture->w = w;
	texture->h = h;
	auto *handle = reinterpret_cast<SDL_Texture*>(texture.get());
	std::lock_guard<std::mutex> guard(fakeMutex);
	textures.emplace(handle, std::move(texture));
	return handle;
}

TTF_Font* fakeFont(int size)
{
	auto font = std::make_unique<FakeFont>();
	font->size = size;
	auto *handle = reinterpret_cast<TTF_Font*>(font.get());
	std::lock_guard<std::mutex> guard(fakeMutex);
	fonts.emplace(handle, std::move(font));
	return handle;
}

SDL_Surface* fakeSurface(int w, int h, int depth)
{
	auto fake = std::make_unique<FakeSurface>();
	fake->surface = std::make_unique<SDL_Surface>();
	fake->surface->w = w;
	fake->surface->h = h;
	fake->surface->pitch = w * ((depth + 7) / 8);
	fake->pixels = std::make_unique<Uint8[]>(fake->surface->pitch * h);
	fake->surface->pixels = fake->pixels.get();

	auto *handle = fake->surface.get();
	std::lock_guard<std::mutex> guard(fakeMutex);
	surfaces.emplace(handle, std::move(fake));
	return handle;
}

int fontHeight(TTF_Font *font)
{
	std::lock_guard<std::mutex> guard(fakeMutex);
	auto it = fonts.find(font);
	return (it == fonts.end()) ? 12 : static_cast<int>(it->second->size * 1.25);
}

std::string pointerString(const void *pointer)
{
	std::ostringstream out;
	out << pointer;
	return out.str();
}

std::string safeText(const char *text)
{
	std::string result = (text != nullptr) ? text : "";
	for (char &c : result)
	{
		if ((c == '\n') || (c == '\r') || (c == '\t'))
		{
			c = ' ';
		}
	}
	if (result.size() > 80)
	{
		result.resize(80);
		result += "...";
	}
	return result;
}

// Dump a call only when the dump switch is enabled. The switch is
// independent from the one below, so real calls can be dumped as well.
#define TESTING_LOG(...) do { \
		if (testing_dump_enabled()) { \
			std::ostringstream out; \
			out << __VA_ARGS__; \
			testing_log(out.str()); \
		} \
	} while (false)

// Resolve the real SDL function that this symbol interposes.
#define TESTING_REAL(name) \
	static auto real_##name = reinterpret_cast<decltype(&name)>(dlsym(RTLD_NEXT, #name))

// Non-null sentinel returned by stubbed create/load calls in headless mode.
static int g_testingStubHandle;

template<typename T>
static T* testingStubHandle()
{
	return reinterpret_cast<T*>(&g_testingStubHandle);
}
}

/******************************************************************************
  Window and renderer
  *****************************************************************************/
extern "C" SDL_Window* SDL_CreateWindow(const char *title, int x, int y,
		int w, int h, Uint32 flags)
{
	TESTING_REAL(SDL_CreateWindow);
	TESTING_LOG("SDL_CreateWindow(title=" << safeText(title) << ", x=" << x
			<< ", y=" << y << ", w=" << w << ", h=" << h
			<< ", flags=" << flags << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_CreateWindow(title, x, y, w, h, flags);
	}
	return testingStubHandle<SDL_Window>();
}

extern "C" SDL_Renderer* SDL_CreateRenderer(SDL_Window *window, int index,
		Uint32 flags)
{
	TESTING_REAL(SDL_CreateRenderer);
	TESTING_LOG("SDL_CreateRenderer(window=" << pointerString(window)
			<< ", index=" << index << ", flags=" << flags << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_CreateRenderer(window, index, flags);
	}
	return testingStubHandle<SDL_Renderer>();
}

extern "C" int SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags)
{
	TESTING_REAL(SDL_SetWindowFullscreen);
	TESTING_LOG("SDL_SetWindowFullscreen(window=" << pointerString(window)
			<< ", flags=" << flags << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_SetWindowFullscreen(window, flags);
	}
	return 0;
}

extern "C" int SDL_RenderSetLogicalSize(SDL_Renderer *renderer, int w, int h)
{
	TESTING_REAL(SDL_RenderSetLogicalSize);
	TESTING_LOG("SDL_RenderSetLogicalSize(renderer="
			<< pointerString(renderer) << ", w=" << w << ", h=" << h << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_RenderSetLogicalSize(renderer, w, h);
	}
	return 0;
}

extern "C" SDL_bool SDL_SetHint(const char *name, const char *value)
{
	TESTING_REAL(SDL_SetHint);
	TESTING_LOG("SDL_SetHint(name=" << safeText(name) << ", value="
			<< safeText(value) << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_SetHint(name, value);
	}
	return SDL_TRUE;
}

extern "C" int SDL_GetRendererOutputSize(SDL_Renderer *renderer, int *w, int *h)
{
	TESTING_REAL(SDL_GetRendererOutputSize);
	if (testing_headless_enabled() == false)
	{
		int result = real_SDL_GetRendererOutputSize(renderer, w, h);
		TESTING_LOG("SDL_GetRendererOutputSize(renderer="
				<< pointerString(renderer) << ") -> "
				<< ((w != nullptr) ? *w : -1) << "x"
				<< ((h != nullptr) ? *h : -1));
		return result;
	}
	if (w != nullptr)
	{
		*w = 1024;
	}
	if (h != nullptr)
	{
		*h = 768;
	}
	TESTING_LOG("SDL_GetRendererOutputSize(renderer="
			<< pointerString(renderer) << ") -> 1024x768");
	return 0;
}

extern "C" int SDL_RenderCopyEx(SDL_Renderer *renderer, SDL_Texture *texture,
		const SDL_Rect *srcrect, const SDL_Rect *dstrect, const double angle,
		const SDL_Point *center, const SDL_RendererFlip flip)
{
	TESTING_REAL(SDL_RenderCopyEx);
	TESTING_LOG("SDL_RenderCopyEx(texture=" << pointerString(texture)
			<< ", dst=(" << ((dstrect != nullptr) ? dstrect->x : -1) << ","
			<< ((dstrect != nullptr) ? dstrect->y : -1) << "), angle="
			<< angle << ", flip=" << static_cast<int>(flip) << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_RenderCopyEx(renderer, texture, srcrect, dstrect,
				angle, center, flip);
	}
	return 0;
}

extern "C" int SDL_RenderClear(SDL_Renderer *renderer)
{
	TESTING_REAL(SDL_RenderClear);
	TESTING_LOG("SDL_RenderClear()");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_RenderClear(renderer);
	}
	return 0;
}

extern "C" void SDL_RenderPresent(SDL_Renderer *renderer)
{
	TESTING_REAL(SDL_RenderPresent);
	TESTING_LOG("SDL_RenderPresent()");
	if (testing_headless_enabled() == false)
	{
		real_SDL_RenderPresent(renderer);
	}
}

extern "C" int SDL_SetRenderDrawColor(SDL_Renderer *renderer, Uint8 r,
		Uint8 g, Uint8 b, Uint8 a)
{
	TESTING_REAL(SDL_SetRenderDrawColor);
	TESTING_LOG("SDL_SetRenderDrawColor(" << static_cast<int>(r) << ","
			<< static_cast<int>(g) << "," << static_cast<int>(b) << ","
			<< static_cast<int>(a) << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_SetRenderDrawColor(renderer, r, g, b, a);
	}
	return 0;
}

/******************************************************************************
  Textures and surfaces
  *****************************************************************************/
extern "C" SDL_Texture* SDL_CreateTexture(SDL_Renderer *renderer, Uint32 format,
		int access, int w, int h)
{
	TESTING_REAL(SDL_CreateTexture);
	TESTING_LOG("SDL_CreateTexture(format=" << format << ", access=" << access
			<< ", w=" << w << ", h=" << h << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_CreateTexture(renderer, format, access, w, h);
	}
	return fakeTexture(w, h);
}

extern "C" SDL_Texture* SDL_CreateTextureFromSurface(SDL_Renderer *renderer,
		SDL_Surface *surface)
{
	TESTING_REAL(SDL_CreateTextureFromSurface);
	int w = (surface != nullptr) ? surface->w : 0;
	int h = (surface != nullptr) ? surface->h : 0;
	TESTING_LOG("SDL_CreateTextureFromSurface(w=" << w << ", h=" << h << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_CreateTextureFromSurface(renderer, surface);
	}
	return fakeTexture(w, h);
}

extern "C" int SDL_UpdateTexture(SDL_Texture *texture, const SDL_Rect *rect,
		const void *pixels, int pitch)
{
	TESTING_REAL(SDL_UpdateTexture);
	TESTING_LOG("SDL_UpdateTexture(texture=" << pointerString(texture)
			<< ", pitch=" << pitch << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_UpdateTexture(texture, rect, pixels, pitch);
	}
	return 0;
}

extern "C" int SDL_QueryTexture(SDL_Texture *texture, Uint32 *format,
		int *access, int *w, int *h)
{
	TESTING_REAL(SDL_QueryTexture);
	if (testing_headless_enabled() == false)
	{
		int result = real_SDL_QueryTexture(texture, format, access, w, h);
		TESTING_LOG("SDL_QueryTexture(texture=" << pointerString(texture)
				<< ") -> " << ((w != nullptr) ? *w : -1) << "x"
				<< ((h != nullptr) ? *h : -1));
		return result;
	}
	std::lock_guard<std::mutex> guard(fakeMutex);
	auto it = textures.find(texture);
	int tw = (it == textures.end()) ? 1 : it->second->w;
	int th = (it == textures.end()) ? 1 : it->second->h;
	if (format != nullptr)
	{
		*format = 0;
	}
	if (access != nullptr)
	{
		*access = 0;
	}
	if (w != nullptr)
	{
		*w = tw;
	}
	if (h != nullptr)
	{
		*h = th;
	}
	TESTING_LOG("SDL_QueryTexture(texture=" << pointerString(texture)
			<< ") -> " << tw << "x" << th);
	return 0;
}

extern "C" void SDL_DestroyTexture(SDL_Texture *texture)
{
	TESTING_REAL(SDL_DestroyTexture);
	TESTING_LOG("SDL_DestroyTexture(texture=" << pointerString(texture) << ")");
	if (testing_headless_enabled() == false)
	{
		real_SDL_DestroyTexture(texture);
		return;
	}
	std::lock_guard<std::mutex> guard(fakeMutex);
	textures.erase(texture);
}

extern "C" SDL_Surface* SDL_CreateRGBSurface(Uint32 flags, int width,
		int height, int depth, Uint32 Rmask, Uint32 Gmask, Uint32 Bmask,
		Uint32 Amask)
{
	TESTING_REAL(SDL_CreateRGBSurface);
	TESTING_LOG("SDL_CreateRGBSurface(w=" << width << ", h=" << height
			<< ", depth=" << depth << ", masks=" << Rmask << "/" << Gmask
			<< "/" << Bmask << "/" << Amask << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_CreateRGBSurface(flags, width, height, depth, Rmask,
				Gmask, Bmask, Amask);
	}
	return fakeSurface(width, height, depth);
}

extern "C" void SDL_FreeSurface(SDL_Surface *surface)
{
	TESTING_REAL(SDL_FreeSurface);
	TESTING_LOG("SDL_FreeSurface(surface=" << pointerString(surface) << ")");
	if (testing_headless_enabled() == false)
	{
		real_SDL_FreeSurface(surface);
		return;
	}
	std::lock_guard<std::mutex> guard(fakeMutex);
	surfaces.erase(surface);
}

/******************************************************************************
  Sound
  *****************************************************************************/
extern "C" SDL_RWops* SDL_RWFromFile(const char *file, const char *mode)
{
	TESTING_REAL(SDL_RWFromFile);
	TESTING_LOG("SDL_RWFromFile(file=" << safeText(file) << ", mode="
			<< safeText(mode) << ")");
	if (testing_headless_enabled() == false)
	{
		return real_SDL_RWFromFile(file, mode);
	}
	return testingStubHandle<SDL_RWops>();
}

extern "C" int Mix_Init(int flags)
{
	TESTING_REAL(Mix_Init);
	TESTING_LOG("Mix_Init(flags=" << flags << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_Init(flags);
	}
	return flags;
}

extern "C" int Mix_OpenAudio(int frequency, Uint16 format, int channels,
		int chunksize)
{
	TESTING_REAL(Mix_OpenAudio);
	TESTING_LOG("Mix_OpenAudio(frequency=" << frequency << ", format="
			<< format << ", channels=" << channels << ", chunksize="
			<< chunksize << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_OpenAudio(frequency, format, channels, chunksize);
	}
	return 0;
}

extern "C" Mix_Chunk* Mix_LoadWAV_RW(SDL_RWops *source, int freesrc)
{
	TESTING_REAL(Mix_LoadWAV_RW);
	TESTING_LOG("Mix_LoadWAV_RW(freesrc=" << freesrc << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_LoadWAV_RW(source, freesrc);
	}
	return testingStubHandle<Mix_Chunk>();
}

extern "C" int Mix_PlayChannel(int channel, Mix_Chunk *chunk, int loops)
{
	TESTING_REAL(Mix_PlayChannel);
	TESTING_LOG("Mix_PlayChannel(channel=" << channel << ", loops="
			<< loops << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_PlayChannel(channel, chunk, loops);
	}
	return 0;
}

extern "C" int Mix_HaltChannel(int channel)
{
	TESTING_REAL(Mix_HaltChannel);
	TESTING_LOG("Mix_HaltChannel(channel=" << channel << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_HaltChannel(channel);
	}
	return 0;
}

extern "C" int Mix_FadeOutChannel(int which, int ms)
{
	TESTING_REAL(Mix_FadeOutChannel);
	TESTING_LOG("Mix_FadeOutChannel(which=" << which << ", ms=" << ms << ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_FadeOutChannel(which, ms);
	}
	return 0;
}

extern "C" int Mix_Volume(int channel, int volume)
{
	TESTING_REAL(Mix_Volume);
	TESTING_LOG("Mix_Volume(channel=" << channel << ", volume=" << volume
			<< ")");
	if (testing_headless_enabled() == false)
	{
		return real_Mix_Volume(channel, volume);
	}
	return volume;
}

/******************************************************************************
  Fonts
  *****************************************************************************/
extern "C" int TTF_Init(void)
{
	TESTING_REAL(TTF_Init);
	TESTING_LOG("TTF_Init()");
	if (testing_headless_enabled() == false)
	{
		return real_TTF_Init();
	}
	return 0;
}

extern "C" TTF_Font* TTF_OpenFont(const char *file, int ptsize)
{
	TESTING_REAL(TTF_OpenFont);
	TESTING_LOG("TTF_OpenFont(file=" << safeText(file) << ", ptsize="
			<< ptsize << ")");
	if (testing_headless_enabled() == false)
	{
		return real_TTF_OpenFont(file, ptsize);
	}
	return fakeFont(ptsize);
}

extern "C" int TTF_FontHeight(const TTF_Font *font)
{
	TESTING_REAL(TTF_FontHeight);
	if (testing_headless_enabled() == false)
	{
		int height = real_TTF_FontHeight(font);
		TESTING_LOG("TTF_FontHeight() -> " << height);
		return height;
	}
	int height = fontHeight(const_cast<TTF_Font*>(font));
	TESTING_LOG("TTF_FontHeight() -> " << height);
	return height;
}

extern "C" int TTF_SizeText(TTF_Font *font, const char *text, int *w, int *h)
{
	TESTING_REAL(TTF_SizeText);
	if (testing_headless_enabled() == false)
	{
		int result = real_TTF_SizeText(font, text, w, h);
		TESTING_LOG("TTF_SizeText(text=" << safeText(text) << ") -> "
				<< ((w != nullptr) ? *w : -1) << "x"
				<< ((h != nullptr) ? *h : -1));
		return result;
	}
	int height = fontHeight(font);
	int width = static_cast<int>(safeText(text).size()) * height / 2;
	if (w != nullptr)
	{
		*w = width;
	}
	if (h != nullptr)
	{
		*h = height;
	}
	TESTING_LOG("TTF_SizeText(text=" << safeText(text) << ") -> "
			<< width << "x" << height);
	return 0;
}

extern "C" SDL_Surface* TTF_RenderText_Blended(TTF_Font *font,
		const char *text, SDL_Color fg)
{
	TESTING_REAL(TTF_RenderText_Blended);
	std::string content = safeText(text);
	int height = fontHeight(font);
	int width = static_cast<int>(content.size()) * height / 2;
	if (width < 1)
	{
		width = 1;
	}
	TESTING_LOG("TTF_RenderText_Blended(text=" << content << ") -> "
			<< width << "x" << height);
	if (testing_headless_enabled() == false)
	{
		return real_TTF_RenderText_Blended(font, text, fg);
	}
	return fakeSurface(width, height, 32);
}

/******************************************************************************
  Input state and events
  *****************************************************************************/
extern "C" Uint32 SDL_GetMouseState(int *x, int *y)
{
	TESTING_REAL(SDL_GetMouseState);
	if (testing_headless_enabled() == false)
	{
		return real_SDL_GetMouseState(x, y);
	}
	if (x != nullptr)
	{
		*x = 0;
	}
	if (y != nullptr)
	{
		*y = 0;
	}
	return 0;
}

extern "C" const Uint8* SDL_GetKeyboardState(int *numkeys)
{
	TESTING_REAL(SDL_GetKeyboardState);
	if (testing_headless_enabled() == false)
	{
		return real_SDL_GetKeyboardState(numkeys);
	}
	static std::vector<Uint8> keys(SDL_NUM_SCANCODES, 0);
	if (numkeys != nullptr)
	{
		*numkeys = static_cast<int>(keys.size());
	}
	return keys.data();
}

extern "C" const char* SDL_GetError(void)
{
	TESTING_REAL(SDL_GetError);
	if (testing_headless_enabled() == false)
	{
		return real_SDL_GetError();
	}
	return "headless";
}

extern "C" int SDL_PollEvent(SDL_Event *event)
{
	TESTING_REAL(SDL_PollEvent);
	int ret;
	if (testing_events_enabled() == true)
	{
		ret = testing_poll_event(event);
	}
	else
	{
		ret = real_SDL_PollEvent(event);
	}
	if (ret == 1)
	{
		testing_record_event(event);
	}
	return ret;
}
