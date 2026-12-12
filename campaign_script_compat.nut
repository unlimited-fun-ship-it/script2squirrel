// campaign_script_compat.nut
// Runtime bridge used by scripts generated with totalwar-script-converter.
//
// It keeps generated scripts portable: all engine access goes through this one
// table. Replace the TODO bodies with your host API (M2EX EOP, a future REX
// script VM, or a standalone harness) without touching generated scripts.
//
// Conventions:
//  - every condition helper returns a bool and receives the trigger context
//    (`ctx`, host-defined; may be a table of exported event fields).
//  - command helpers may be no-ops in hosts that do not implement that command;
//    they log instead of failing so one missing feature cannot kill the script.
//  - consoleCommand() routes through the host console. M2EX supplies
//    M2TWEOP.callConsole(command, args); other hosts can set CS.consoleHandler.

local M = {};

// ---- host hooks -----------------------------------------------------------
// M2EX: callConsole(cmd, args) exists. Hosts without a console can override
// consoleHandler with function(line) { ... }.
M.consoleHandler = null;

local function log(msg) {
    if (M.logHandler != null) { M.logHandler(msg); return; }
    try { M2TWEOP.callConsole("log", msg); } catch (e) { print("[totalwar-script-converter] " + msg + "\n"); }
}

M.setLogHandler = function(fn) { M.logHandler = fn; };
M.setConsoleHandler = function(fn) { M.consoleHandler = fn; };
M.log = log;

// ---- counters -------------------------------------------------------------
local counters = {};
local persistentCounters = {};

M.declareCounter = function(name) {
    if (!(name in counters)) counters[name] <- 0;
};
M.declareCounterPersistent = function(name) {
    M.declareCounter(name);
    persistentCounters[name] <- true;
};
M.getCounter = function(name) {
    return (name in counters) ? counters[name] : 0;
};
M.incCounter = function(name, amount) {
    M.declareCounter(name);
    counters[name] = counters[name] + amount;
};
M.setCounter = function(name, amount) {
    counters[name] = amount;
};
M.compareCounter = function(name, op, value) {
    local a = M.getCounter(name);
    switch (op) {
        case "==": return a == value;
        case "!=": return a != value;
        case "<":  return a < value;
        case "<=": return a <= value;
        case ">":  return a > value;
        case ">=": return a >= value;
    }
    log("compareCounter: bad operator " + op);
    return false;
};

// ---- conditions -----------------------------------------------------------
M.factionType = function(ctx) {
    if (ctx != null && typeof ctx == "table" && "factionType" in ctx) return ctx.factionType;
    log("factionType: host context does not export factionType");
    return "";
};

M.trait = function(ctx, name, op, value) {
    if (M.traitHandler != null) return M.traitHandler(ctx, name, op, value);
    log("trait: no traitHandler registered for " + name);
    return false;
};

M.isPlayerTurn = function(ctx) {
    if (M.playerTurnHandler != null) return M.playerTurnHandler(ctx);
    log("isPlayerTurn: no playerTurnHandler registered");
    return false;
};
M.compareTreasury = function(ctx, op, value) {
    if (M.treasuryHandler != null) return M.treasuryHandler(ctx, op, value);
    log("compareTreasury: no treasuryHandler registered");
    return false;
};
M.settlementOwner = function(ctx, settlement, faction) {
    if (M.settlementOwnerHandler != null) return M.settlementOwnerHandler(ctx, settlement, faction);
    log("settlementOwner: no settlementOwnerHandler registered: " + settlement + " -> " + faction);
    return false;
};
M.settlementBuildingExists = function(ctx, building, op) {
    if (M.settlementBuildingHandler != null) return M.settlementBuildingHandler(ctx, building, op);
    log("settlementBuildingExists: no settlementBuildingHandler registered: " + building);
    return false;
};

M.condition = function(ctx, text) {
    if (M.conditionHandler != null) return M.conditionHandler(ctx, text);
    log("unmapped condition (treated as false): " + text);
    return false;
};

// Kept for compatibility with earlier generated scripts.
M.unsupportedCondition = function(ctx, text) {
    log("unsupported condition (treated as false): " + text);
    return false;
};

M.compareTurn = function(ctx, op, value) {
    if (M.turnHandler != null) return M.turnHandler(ctx, op, value);
    log("compareTurn: no turnHandler registered");
    return false;
};
M.compareYear = function(ctx, op, value) {
    if (M.yearHandler != null) return M.yearHandler(ctx, op, value);
    log("compareYear: no yearHandler registered");
    return false;
};
M.compareEventCounter = function(ctx, name, op, value) {
    if (M.eventCounterHandler != null) return M.eventCounterHandler(ctx, name, op, value);
    log("compareEventCounter: no eventCounterHandler registered: " + name);
    return false;
};
M.settlementIs = function(ctx, name) {
    if (M.settlementHandler != null) return M.settlementHandler(ctx, name);
    log("settlementIs: no settlementHandler registered: " + name);
    return false;
};
M.buildingIs = function(ctx, name) {
    if (M.buildingHandler != null) return M.buildingHandler(ctx, name);
    log("buildingIs: no buildingHandler registered: " + name);
    return false;
};
M.factionIsAlive = function(ctx, name) {
    if (M.factionAliveHandler != null) return M.factionAliveHandler(ctx, name);
    log("factionIsAlive: no factionAliveHandler registered: " + name);
    return false;
};

// ---- commands -------------------------------------------------------------
M.consoleCommand = function(line) {
    if (M.consoleHandler != null) { M.consoleHandler(line); return; }
    try {
        // M2EX EOP exposes callConsole(command, args); pass the whole line as command.
        M2TWEOP.callConsole(line, "");
    } catch (e) {
        log("consoleCommand (no host console): " + line);
    }
};

M.setFactionStanding = function(f1, f2, value) {
    if (M.factionStandingHandler != null) { M.factionStandingHandler(f1, f2, value); return; }
    log("setFactionStanding: no factionStandingHandler registered: " + f1 + " " + f2 + " " + value);
};
M.killCharacter = function(name) {
    if (M.killCharacterHandler != null) { M.killCharacterHandler(name); return; }
    log("killCharacter: no killCharacterHandler registered: " + name);
};
M.setEventCounter = function(name, value) {
    M.setCounter(name, value);
    if (M.eventCounterSetHandler != null) M.eventCounterSetHandler(name, value);
};
M.giveTrait = function(character, trait, value) {
    if (M.giveTraitHandler != null) { M.giveTraitHandler(character, trait, value); return; }
    log("giveTrait: no giveTraitHandler registered: " + character + " " + trait + " " + value);
};

M.command = function(line) {
    log("unsupported command (not executed): " + line);
};

M.commandBlock = function(name, fields) {
    log("unsupported block command (not executed): " + name);
};

M.historicEvent = function(id) {
    if (M.historicEventHandler != null) { M.historicEventHandler(id); return; }
    log("historicEvent: no historicEventHandler registered: " + id);
};

M.waitMonitors = function() {
    if (M.waitMonitorsHandler != null) M.waitMonitorsHandler();
};

M.terminate = function() {
    if (M.terminateHandler != null) M.terminateHandler();
};

// ---- lowered text-script constructs --------------------------------------
// for_each: hosts provide the entity iteration (M2EX/REX bindings or a harness).
M.forEach = function(kind, scope, id, body) {
    if (M.forEachHandler != null) return M.forEachHandler(kind, scope, id, body);
    log("forEach: no forEachHandler registered (kind=" + kind + ", scope=" + scope + ", id=" + id + ")");
};

// holding_while: all iterations run immediately (blocking), matching the text engine.
// A host that must not block can implement holdingWhileHandler itself (e.g. tick-sliced).
M.holdingWhile = function(condFn, bodyFn) {
    if (M.holdingWhileHandler != null) return M.holdingWhileHandler(condFn, bodyFn);
    local iterations = 0;
    while (condFn()) {
        bodyFn();
        iterations++;
        if (iterations >= 1000000) {
            log("holdingWhile: hit 1,000,000 iteration cap; aborting loop");
            break;
        }
    }
};

// goto/set_label: no faithful Squirrel lowering (no goto); hosts may implement a
// state-machine dispatcher through these handlers. Default logs instead of failing.
M.setLabel = function(name) {
    if (M.labelHandler != null) { M.labelHandler(name); return; }
    log("setLabel: control flow not implemented by host: " + name);
};
M.goto = function(name) {
    if (M.gotoHandler != null) { M.gotoHandler(name); return; }
    log("goto: control flow not implemented by host: " + name);
};

// ---- event/tick registration ---------------------------------------------
// Hosts that own the event loop register the callbacks here once.
M.onEvent = function(name, fn) {
    if (M.eventRegistrar != null) { M.eventRegistrar(name, fn); return; }
    log("onEvent: no eventRegistrar registered for " + name + " (script not active)");
};
M.onConditions = function(fn) {
    if (M.tickRegistrar != null) { M.tickRegistrar(fn); return; }
    log("onConditions: no tickRegistrar registered (script not active)");
};

return M;
