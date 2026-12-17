-- Create a missing map in auto_map mode.
-- The server calls f with exactly five string parameters:
--   f(map_name, x, y, z, map_size)
function f(map_name, x, y, z, map_size)

size = tonumber(map_size)

-- Create the map (square, 32x32 tiles) and wire up its offscreen handler.
map_new(map_name, size, size, 32, 32)
map_set_offscreen(map_name, "offscreen.lua")

-- Remember which grid cell this map occupies so offscreen.lua can find its
-- neighbours.
map_attribute_set(map_name, "x", x)
map_attribute_set(map_name, "y", y)
map_attribute_set(map_name, "z", z)

-- Pick a random terrain and fill the new map with it.  The set_map_* scripts
-- take (map_name, width, height), all as strings.
scripts = {
	"set_map_grass.lua",
	"set_map_desert.lua",
	"set_map_water.lua",
}
size_string = tostring(size)
script = scripts[math.random(1, #scripts)]
call_script(script, map_name, size_string, size_string)

return 0

end
