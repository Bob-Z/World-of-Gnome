cmake_minimum_required(VERSION 3.10)

find_package(PkgConfig REQUIRED)
pkg_search_module(SDL2 REQUIRED sdl2)
pkg_search_module(SDL2NET REQUIRED SDL2_net>=2.0.0)
pkg_search_module(SDL2TTF REQUIRED SDL2_ttf>=2.0.12)
pkg_search_module(LUA REQUIRED lua5.5 lua5.4 lua-5.4 lua54)

find_package(Protobuf REQUIRED)
find_package(nlohmann_json 3.2.0 REQUIRED)

set(COMMON_PATH ../common/)
include_directories(${COMMON_PATH})
include_directories(${COMMON_PATH}/Context)
include_directories(${COMMON_PATH}/Network)
include_directories(${SDL2_INCLUDE_DIRS})
include_directories(${SDL2NET_INCLUDE_DIRS})
include_directories(${SDL2TTF_INCLUDE_DIRS})
include_directories(${LUA_INCLUDE_DIRS})
include_directories(${CMAKE_BINARY_DIR}/common/proto)

add_executable(test_datamanager
	test_datamanager.cpp
)

target_link_libraries(test_datamanager
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME datamanager COMMAND test_datamanager)

add_executable(test_network_frame
	test_network_frame.cpp
)

target_link_libraries(test_network_frame
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME network_frame COMMAND test_network_frame)

add_executable(test_connection
	test_connection.cpp
)

target_link_libraries(test_connection
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME connection COMMAND test_connection)

add_executable(test_scram_sha256
	test_scram_sha256.cpp
)

target_link_libraries(test_scram_sha256
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME scram_sha256 COMMAND test_scram_sha256)

add_executable(test_context_lifecycle
	test_context_lifecycle.cpp
)

target_link_libraries(test_context_lifecycle
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME context_lifecycle COMMAND test_context_lifecycle)

add_executable(test_auto_map
	test_auto_map.cpp
)

target_link_libraries(test_auto_map
	common
	${SDL2_LIBRARIES}
	${SDL2NET_LIBRARIES}
	${SDL2TTF_LIBRARIES}
	${LUA_LIBRARIES}
	${Protobuf_LIBRARIES}
	nlohmann_json::nlohmann_json
)

add_test(NAME auto_map COMMAND test_auto_map)
