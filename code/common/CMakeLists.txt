cmake_minimum_required(VERSION 3.10)
enable_language(CXX)
enable_language(C)

add_subdirectory(proto)

project(common)
set(VERSION 0.0.0)

find_package(PkgConfig REQUIRED)

pkg_search_module(SDL2 REQUIRED sdl2)
pkg_search_module(SDL2NET REQUIRED SDL2_net>=2.0.0)
include_directories(
	${SDL2_INCLUDE_DIRS}
        ${SDL2NET_INCLUDE_DIRS}
)

# for LUA
pkg_search_module(LUA REQUIRED lua5.5 lua5.4 lua-5.4 lua54)
set(LUA_INCLUDE_DIR ${LUA_INCLUDE_DIRS})
include_directories(${LUA_INCLUDE_DIR})

#for protobuf
include(FindProtobuf)
find_package(Protobuf REQUIRED)

# SCRAM-SHA-256 cryptographic primitives and SASLprep
find_package(OpenSSL REQUIRED)
pkg_search_module(ICU REQUIRED icu-uc)
include_directories(${ICU_INCLUDE_DIRS})

# for generated protobuf
include_directories(${CMAKE_BINARY_DIR}/common/proto)

# for JSON
find_package(nlohmann_json 3.2.0 REQUIRED)

include_directories(.)
include_directories(./Context)
include_directories(./Network)

add_library(
	${PROJECT_NAME}
	SHARED

	Context/Context.cpp
	Context/ContextContainer.cpp
	Context/ContextGetter.cpp
	DataManager.cpp
	entry.cpp
	file.cpp
	font.cpp
	item.cpp
	Lock.cpp
	LockGuard.cpp
	log.cpp
	lua_script.cpp
	map.cpp
	mutex.cpp
	Network/Connection.cpp
	Network/network.cpp
	RunningAction.cpp
	ScramSha256.cpp
	Serializer.cpp
	Selection.cpp
	util.cpp
)

target_link_libraries (${PROJECT_NAME} PRIVATE
        ${LUA_LIBRARIES}
        proto
        ${PROTOBUF_LIBRARY}
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	nlohmann_json::nlohmann_json
	OpenSSL::Crypto
	${ICU_LIBRARIES}
)
