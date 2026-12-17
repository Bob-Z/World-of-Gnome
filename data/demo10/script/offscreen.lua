function f (dest_x,dest_y)

-- text = string.format("offscreen coord = %d,%d",dest_x,dest_y)
-- print_text_debug(text)

player_id = player_get_id()

-- npc stay on their map
npc = character_get_npc(player_id)
if( npc == 1 ) then
	return
end

map = character_get_map(player_id)

map_w = character_get_map_w(map)
map_h = character_get_map_h(map)

map_x = map_attribute_get(map,"x")
map_y = map_attribute_get(map,"y")
map_z = map_attribute_get(map,"z")
-- map_attribute_get returns -1 when the attribute is missing; default to layer 0
if map_z == nil or map_z == -1 then
	map_z = 0
end

new_map_x = map_x
new_map_y = map_y

player_x = tonumber(dest_x)
player_y = tonumber(dest_y)

-- Get new map coordinates
if( tonumber(dest_x) < 0 ) then
	new_map_x = map_x - 1
end
if( tonumber(dest_x) >= map_w ) then
	new_map_x = map_x + 1
end
if( tonumber(dest_y) < 0 ) then
	new_map_y = map_y - 1
end
if( tonumber(dest_y) >= map_h ) then
	new_map_y = map_y + 1
end

-- Maps are named M<X>_<Y>_<Z>; walking off an edge keeps the same Z layer
new_map = string.format("M%d_%d_%d",new_map_x,new_map_y,map_z)

new_map_w = character_get_map_w(new_map)
new_map_h = character_get_map_h(new_map)

if( new_map_w ~= -1  ) then
	-- Set player coordinates on new map
	if( tonumber(dest_x) < 0 ) then
		player_x = new_map_w-1
	end
	if( tonumber(dest_x) >= map_w ) then
		player_x = 0
	end
	if( tonumber(dest_y) < 0 ) then
		player_y = new_map_h-1
	end
	if( tonumber(dest_y) >= map_h ) then
		player_y = 0
	end

	-- Avoid player being outside a map
	if( player_x >= new_map_w ) then
		player_x = new_map_w -1
	end
	if( player_y >= new_map_h ) then
		player_y = new_map_h -1
	end
end

-- Missing maps are created server-side, so just place the character.
res = character_set_pos(player_id,new_map,player_x,player_y)

return res

end
