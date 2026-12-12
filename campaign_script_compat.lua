-- campaign_script_compat.lua
--
-- Minimal Lua compatibility shim for totalwar-script-converter's `lua` target.
--
-- The converter emits a generic Lua module; this file defines the `CS` table it
-- calls. It is deliberately a shim: wire the TODO bodies to your host
-- (M2TWEOP/EOP, M2EX, a test harness, or your own Lua runtime).
--
-- Load it as a module from the generated script:
--   local CS = require("campaign_script_compat")

local CS = {}

local function log(message)
    print("[totalwar-script-converter] " .. tostring(message) .. "\n")
end

CS.eventHandlers = {}
CS.conditionHandlers = {}
CS.conditionEvaluator = nil
CS.commandHandler = nil
CS.counters = {}

function CS.onEvent(name, handler)
    CS.eventHandlers[name] = CS.eventHandlers[name] or {}
    table.insert(CS.eventHandlers[name], handler)
end

function CS.onConditions(handler)
    table.insert(CS.conditionHandlers, handler)
end

-- TODO: implement condition parsing/evaluation in the host.
function CS.condition(ctx, text)
    if CS.conditionEvaluator then
        return CS.conditionEvaluator(ctx, text)
    end
    log("unmapped condition: " .. tostring(text))
    return false
end

-- TODO: route commands to the host console/engine.
function CS.command(text)
    if CS.commandHandler then
        return CS.commandHandler(text)
    end
    log("unmapped command: " .. tostring(text))
end

function CS.declareCounterPersistent(name)
    CS.counters[name] = CS.counters[name] or 0
end

function CS.forEach(header, handler)
    -- TODO: parse the for_each header and iterate host entities.
    log("unmapped for_each: " .. tostring(header))
end

function CS.load()
    for _, handler in ipairs(CS.conditionHandlers) do
        handler({})
    end
end

return CS
