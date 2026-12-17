function file_exists(name)
   local f=io.open(name,"r")
   if f~=nil then io.close(f) return true else return false end
end

function f (map_name,width,height)

player_id = player_get_id()
map = character_get_map(player_id)

if width ~= nil then
	map_w = tonumber(width)
else
	map_w = character_get_map_w(map)
end
if height ~= nil then
	map_h = tonumber(height)
else
	map_h = character_get_map_h(map)
end

-- Tile type is supplied by the caller (legacy "tile_type" argument/global).
tile_type = tile_type or "grass"

-- determine if the exact name exists
full_name = string.format("%s/image/tile/%s",get_base_directory(),tile_type)
ret = file_exists(full_name)
if ret == true then
	-- actually set tiles
	for x=0,map_w-1 do
		for y=0,map_h-1 do
			tile_name = string.format("tile/%s",tile_type)
			map_set_tile_no_update(map_name,0,tile_name,x,y)
		end
	end
	map_broadcast(map_name);
	return
end

-- determine max number of image of the same type
max_img = 1
ret = true
while ret == true do
	max_img = max_img + 1 
	full_name = string.format("%s/image/tile/%s%d.png",get_base_directory(),tile_type,max_img)
	ret = file_exists(full_name)
end
max_img = max_img - 1

-- actually set tiles
for x=0,map_w-1 do
	for y=0,map_h-1 do
		tile_name = string.format("tile/%s%d.png",tile_type,math.random(1,max_img))
		map_set_tile_no_update(map_name,0,tile_name,x,y)
	end
end
map_broadcast(map_name);

end
