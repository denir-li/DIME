-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
-- 依 keys.txt 操作 MAME 裡的 NEO，每行一個動作 / drive the NEO in MAME from keys.txt, one action a line
--   key A+B  同時按下 / press together     wait N  等 N 幀 / wait N frames     shot F  畫面存到 F / save the screen to F
local m = manager.machine
local acts, fields = {}, {}
for l in io.lines('keys.txt') do acts[#acts + 1] = l end
for r = 0, 15 do
    for _, x in pairs(m.ioport.ports[':ROW' .. r].fields) do
        local n = x.name:match('^(.-) %[')
        if n then fields[n] = x end
    end
end
local i, wait, held = 1, 0, nil

local function shot(path)
    local s, o = m.screens[':screen'], io.open(path, 'w')
    for y = 0, s.height - 1 do
        local r = {}
        for x = 0, s.width - 1 do r[#r + 1] = (s:pixel(x, y) & 0xffffff) == 0x25302a and '1' or '0' end
        o:write(table.concat(r), '\n')
    end
    o:close()
end

emu.register_frame_done(function()
    if wait > 0 then
        wait = wait - 1
        if held and wait == 6 then
            for _, k in ipairs(held) do k:clear_value() end
            held = nil
        end
        return
    end
    local a = acts[i]
    i = i + 1
    if not a then m:exit() return end
    local c, v = a:match('^(%S+) ?(.*)$')
    if c == 'wait' then
        wait = tonumber(v)
    elseif c == 'shot' then
        shot(v)
    elseif c == 'key' then
        held = {}
        for k in v:gmatch('[^+]+') do
            held[#held + 1] = assert(fields[k], 'no key ' .. k)
            fields[k]:set_value(1)
        end
        wait = 10
    end
end)
