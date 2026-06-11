-- lews startup script. Runs once at launch, after the world API is bound.

lews.log("scripting online (" .. _VERSION .. ")")

-- Event hook example: uncomment to react when the player breaks a block.
-- The engine calls this for every BlockBroken event.
--
-- function on_block_broken(x, y, z)
--     lews.log("broke a block at " .. x .. "," .. y .. "," .. z)
--     -- e.g. drop a marker block of planks (type 6) just above:
--     -- lews.set_block(x, y + 1, z, 6)
-- end
