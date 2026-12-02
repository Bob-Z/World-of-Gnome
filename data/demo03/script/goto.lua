function f(map, x, y)
	local id = player_get_id()
	local item = inventory_get_by_name(id, "artefact")

	if map == "lake" and item ~= nil then
		map = "magic_lake"
	end

	character_set_pos(id, map, x, y)
end
