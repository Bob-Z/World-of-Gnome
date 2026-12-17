cmake_minimum_required(VERSION 3.10)
enable_language(CXX)
enable_language(C)

project(wog_client)
set(VERSION 0.0.0)

find_package(PkgConfig REQUIRED)

pkg_search_module(SDL2 REQUIRED sdl2)
pkg_search_module(SDL2NET REQUIRED SDL2_net>=2.0.0)
pkg_search_module(SDL2MIXER REQUIRED SDL2_mixer>=2.0.0)
pkg_search_module(SDL2TTF REQUIRED SDL2_ttf>=2.0.12)
include_directories(
        ${SDL2_INCLUDE_DIRS}
        ${SDL2NET_INCLUDE_DIRS}
        ${SDL2MIXER_INCLUDE_DIRS}
        ${SDL2TTF}
)

pkg_search_module(LUA REQUIRED lua5.5 lua5.4 lua-5.4 lua54)
set(LUA_INCLUDE_DIR ${LUA_INCLUDE_DIRS})
include_directories(${LUA_INCLUDE_DIR})

find_package(Protobuf REQUIRED)
include_directories( ${Protobuf_INCLUDE_DIRS} )
include_directories(${CMAKE_BINARY_DIR}/common/proto)

set(COMMON_PATH ../common/)
include_directories(${COMMON_PATH})
include_directories(${COMMON_PATH}/Context)
include_directories(${COMMON_PATH}/Network)

set(SDL_ITEM_PATH ../sdl_item/)
include_directories(${SDL_ITEM_PATH}/include)

include_directories(.)
include_directories(ui)
include_directories(FileManager)

add_executable(
	${PROJECT_NAME}	

	Camera.cpp
	CharacterMarquee.cpp
	auto_map_client.cpp
	client.cpp
	client_conf.cpp
	DataManager/DataManagerClient.cpp
	DataManager/FileStatus.cpp
	EffectManager.cpp
	file_client.cpp
	Testing.cpp
	TestingSdl.cpp
	imageDB.cpp
	lua_client.cpp
	main_client.cpp
	network_client.cpp
	parser_client.cpp
	screen.cpp
	scr_login.cpp
	scr_play.cpp
	scr_select.cpp
	scr_create.cpp
	sfx.cpp
	textview.cpp
	ui_play.cpp
	ui/ChatBox.cpp
	ui/ChatEditBox.cpp
	ui/ChatHistoryBox.cpp
	ui/ui_items.cpp
	ui/ui_input.cpp
)

# Bundle login-screen resources next to the binary: the LOGIN screen is shown
# before any server connection exists, so it cannot rely on on-demand file
# fetching.
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/resource/Ubuntu-C.ttf
		$<TARGET_FILE_DIR:${PROJECT_NAME}>/Ubuntu-C.ttf
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/resource/splash.jpg
		$<TARGET_FILE_DIR:${PROJECT_NAME}>/splash.jpg)

target_link_libraries (
	${PROJECT_NAME}
	
	${LUA_LIBRARIES}
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2MIXER_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	sdl_item
	${Protobuf_LIBRARIES}
)
