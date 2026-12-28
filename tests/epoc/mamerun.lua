-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent
-- mamerun.lua - 依指令檔自動操作 MAME 裡的 EPOC 機器 / drive an emulated EPOC machine from a script
--   mame osaris -autoboot_script mamerun.lua   （指令檔路徑放在環境變數 DIME_MAME_SCRIPT）
-- 指令（一行一個）/ commands:
--   wait N        等 N 個畫格（約 N/64 秒）/ wait N frames
--   type TEXT     用 natural keyboard 打字 / type text
--   key CODE      特殊鍵，例如 {ENTER} {ESC} {UP} / coded key
--   chord A+B     同時按住幾個鍵（MAME 的按鍵名稱，例如 Ctrl+Space）/ hold keys together
--   tap X Y       用觸控筆點螢幕座標（截圖的點座標）/ tap the touch screen at pixel X,Y
--   snap          存一張截圖（snap/ 目錄，依序編號）/ save a snapshot
--   save NAME     存模擬機狀態（sta/ 目錄）/ save a machine state
--   load NAME     載入模擬機狀態 / load a machine state
--   quit          結束 / exit
-- 執行中可把指令寫進 DIME_MAME_CMD（預設 /tmp/mame_cmd），會插隊執行，執行完刪掉檔案
-- While running, commands written to DIME_MAME_CMD (default /tmp/mame_cmd) run ahead of the script; the file is then deleted
local cmds, i, waitleft = {}, 1, 0
local f = io.open(os.getenv("DIME_MAME_SCRIPT") or "script.txt", "r")
for line in f:lines() do
    local op, arg = line:match("^(%S+)%s*(.*)$")
    if op and op:sub(1, 1) ~= "#" then cmds[#cmds + 1] = { op, arg } end
end
f:close()

-- 觸控：像素 -> 觸控值（OsariS 的 PORT_MINMAX；整個 440x200 畫面含左右的按鍵區）
--   touch: pixels to digitiser values; the whole screen counts, key areas at the sides included
local TX0, TX1, TY0, TY1, W, H = 310, 3830, 690, 3350, 440, 200
do  -- 其他機型：DIME_TOUCH="TX0,TX1,TY0,TY1,W,H"（5mx：50,3990,280,3940,695,305；Series 5：100,3990,245,4087,695,305）/ other machines
    local t = os.getenv("DIME_TOUCH")
    if t then TX0, TX1, TY0, TY1, W, H = t:match("(%d+),(%d+),(%d+),(%d+),(%d+),(%d+)")
        TX0, TX1, TY0, TY1, W, H = tonumber(TX0), tonumber(TX1), tonumber(TY0), tonumber(TY1), tonumber(W), tonumber(H) end
end
local pen, held = nil, nil
local cmdfile, extra, tick, xwait = os.getenv("DIME_MAME_CMD") or "/tmp/mame_cmd", {}, 0, 0
local function poll_cmdfile()                   -- 插隊指令 / out-of-band commands
    local f = io.open(cmdfile, "r")
    if not f then return end
    for line in f:lines() do
        local op, arg = line:match("^(%S+)%s*(.*)$")
        if op then extra[#extra + 1] = { op, arg } end
    end
    f:close()
    os.remove(cmdfile)
end
local function named(name)                      -- 依按鍵名稱找欄位 / field by key name
    for _, port in pairs(manager.machine.ioport.ports) do
        for fname, f in pairs(port.fields) do if fname == name then return f end end
    end
end
local function field(port)
    for _, f in pairs(manager.machine.ioport.ports[port].fields) do return f end
end
local function step()
    if held then                                -- 先按修飾鍵，再按主鍵，最後一起放開
        held.n = held.n + 1                     -- modifiers first, then the key, then release
        if held.n == 4 then held.f[#held.f]:set_value(1) end
        if held.n == 12 then for _, f in ipairs(held.f) do f:set_value(0) end; held = nil end
        return
    end
    if pen then                                 -- 放開觸控筆 / release the pen
        pen.n = pen.n - 1
        if pen.n == 0 then field(":TOUCH"):set_value(0); pen = nil end
        return
    end
    tick = tick + 1
    if tick % 16 == 0 then poll_cmdfile() end
    local nk = manager.machine.natkeyboard
    if xwait > 0 then xwait = xwait - 1; return end       -- 插隊指令自己的等待 / wait of out-of-band commands
    if #extra == 0 and waitleft > 0 then waitleft = waitleft - 1; return end
    while #extra > 0 or i <= #cmds do
        if #extra == 0 and waitleft > 0 then return end   -- 插隊指令做完，主腳本還在等 / main script still waiting
        local op, arg
        local fromx = #extra > 0
        if fromx then op, arg = extra[1][1], extra[1][2]; table.remove(extra, 1)
        else op, arg = cmds[i][1], cmds[i][2]; i = i + 1 end
        local function setwait(n) if fromx then xwait = n else waitleft = n end end
        if op == "wait" then setwait(tonumber(arg)); return
        elseif op == "type" then nk:post(arg); setwait(4 * #arg + 8); return
        elseif op == "key" then nk:post_coded(arg); setwait(16); return
        elseif op == "chord" then
            held = { n = 0, f = {} }
            for name in arg:gmatch("[^+]+") do
                local f = named(name)
                if f then held.f[#held.f + 1] = f end
            end
            for k = 1, #held.f - 1 do held.f[k]:set_value(1) end
            if #held.f == 0 then held = nil end
            return
        elseif op == "tap" then
            local x, y = arg:match("(%d+)%s+(%d+)")
            field(":TOUCHX"):set_value(math.floor(TX0 + (TX1 - TX0) * tonumber(x) / (W - 1)))
            field(":TOUCHY"):set_value(math.floor(TY0 + (TY1 - TY0) * tonumber(y) / (H - 1)))
            field(":TOUCH"):set_value(1)
            pen = { n = 6 }; setwait(40); return
        elseif op == "snap" then manager.machine.video:snapshot()
        elseif op == "save" then manager.machine:save(arg); setwait(30); return
        elseif op == "load" then manager.machine:load(arg); setwait(30); return
        elseif op == "quit" then manager.machine:exit(); return
        end
    end
end
dime_sub = emu.add_machine_frame_notifier(step)
