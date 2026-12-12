-- SPDX-License-Identifier: GPL-2.0-or-later
-- EN: Observe source lines and selected Lua frames using the runtime's debug hook.
-- RU: Наблюдает строки и выбранные кадры Lua через отладочный hook интерпретатора.

local count = tonumber(arg[1])
local observations = {}
for i = 1, count do
    local offset = 2 + (i - 1) * 4
    observations[i] = {file = arg[offset], line = tonumber(arg[offset + 1]),
                       step = arg[offset + 2], frame = tonumber(arg[offset + 3])}
end

local first = 2 + count * 4
local target = arg[first]
local args = {[0] = target}
for i = first + 1, #arg do
    args[#args + 1] = arg[i]
end
arg = args
local unpack_args = table.unpack or unpack
local position, until_depth = 1, nil
local done = {}
local script = assert(loadfile(target))

-- EN: Return whether source path refers to the same file as wanted.
-- RU: Проверяет, совпадает ли путь source с файлом wanted.
local function matches(source, wanted)
    local file = source:gsub("^@", ""):gsub("\\", "/"):gsub("^%./", "")
    local name = wanted:gsub("\\", "/")
    return file == name or name:sub(-#file - 1) == "/" .. file
end

-- EN: Observe Lua frames at a matching line and advance the typed step sequence.
-- RU: Осматривает кадры Lua на совпавшей строке и выполняет следующий шаг последовательности.
local function hook(_, line)
    local point = observations[position]
    local info = debug.getinfo(2, "Sn")
    if not point or not info or info.source:sub(1, 1) ~= "@" then return end
    local depth = 1
    while debug.getinfo(depth + 2, "f") do depth = depth + 1 end
    if until_depth then
        if (point.step == "next" and depth > until_depth) or
           (point.step == "finish" and depth >= until_depth) then return end
        until_depth = nil
    else
        if point.file ~= "" and (not matches(info.source, point.file) or line ~= point.line) then return end
        if point.step == "step" or point.step == "next" or point.step == "finish" then
            until_depth = depth
            return
        end
    end
    local top = math.min(point.frame + 2, depth + 1)
    for level = 2, math.min(13, depth + 1) do
        local frame = debug.getinfo(level, "Sln")
        print(string.format("%s:%d · %s", frame.short_src, frame.currentline, frame.name or "chunk"))
    end
    for i = 1, 24 do
        local name, value = debug.getlocal(top, i)
        if not name then break end
        local kind = type(value)
        if kind == "string" then value = string.sub(value, 1, 160)
        elseif kind ~= "number" and kind ~= "boolean" and kind ~= "nil" then value = "<" .. kind .. ">" end
        print(name .. " = " .. tostring(value))
    end
    position = position + 1
    if position > #observations then
        debug.sethook()
        error(done, 0)
    end
    local next_point = observations[position]
    if next_point.file == "" and (next_point.step == "step" or next_point.step == "next" or
       next_point.step == "finish") then
        until_depth = depth
    elseif next_point.file == "" and next_point.step == "continue" then
        position = position + 1
        if position > #observations then debug.sethook() end
    end
end

debug.sethook(hook, "l")
local success, message = xpcall(function() script(unpack_args(args)) end, function(error_value)
    if error_value == done then return done end
    return debug.traceback(error_value, 2)
end)
debug.sethook()
if not success and message ~= done then
    io.stderr:write(tostring(message), "\n")
    os.exit(1)
end
