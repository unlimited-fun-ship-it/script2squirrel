// totalwar-script-converter core: campaign text script -> Squirrel conversion.
// Shared by the CLI (totalwar_script_converter.cpp) and the Windows GUI (gui_win32.cpp).
#pragma once

// totalwar-script-converter — standalone, dependency-free campaign text script -> Squirrel converter.
//
// Native port of totalwar_script_converter.py (same grammar, lowering, report and CLI). Single
// translation unit, standard library only: build with
//   g++ -O2 -std=c++17 totalwar_script_converter.cpp -o totalwar-script-converter
// or cross-compile for Windows with x86_64-w64-mingw32-g++ -static.
//
// Assembled by an AI agent (DeepSeek); no human review.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static std::string trim(std::string_view s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) {
        ++b;
    }
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) {
        --e;
    }
    return std::string(s.substr(b, e - b));
}

static std::string lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

static bool starts_with_ci(std::string_view s, std::string_view prefix) {
    if (s.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

static std::vector<std::string> split_words(std::string_view s) {
    // Python: str.split() without arguments splits on runs of whitespace.
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        const size_t b = i;
        while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        if (i > b) {
            out.emplace_back(s.substr(b, i - b));
        }
    }
    return out;
}

static std::string basename_of(std::string_view path) {
    return fs::path(std::string(path)).filename().string();
}

static std::string strip_quotes(std::string s) {
    while (!s.empty() && s.front() == '"') {
        s.erase(s.begin());
    }
    while (!s.empty() && s.back() == '"') {
        s.pop_back();
    }
    return s;
}

static std::string sq_string(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

static std::string json_string(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                out += buf;
            }
            else {
                out.push_back(c);
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

// ---------------------------------------------------------------------------
// Version + update check (GitHub releases)
// ---------------------------------------------------------------------------

#define SCRIPT2SQUIRREL_VERSION "0.8.0"
#define SCRIPT2SQUIRREL_RELEASE_URL "https://github.com/unlimited-fun-ship-it/totalwar-script-converter/releases/latest"
#define SCRIPT2SQUIRREL_API_HOST "api.github.com"
#define SCRIPT2SQUIRREL_API_PATH "/repos/unlimited-fun-ship-it/totalwar-script-converter/releases/latest"

struct UpdateCheck {
    bool ok = false;
    bool newer = false;
    std::string latest;
    std::string url;
    std::string error;
};

static std::vector<int> parse_version_numbers(const std::string& version) {
    std::vector<int> numbers;
    int current = 0;
    bool in_number = false;
    for (char c : version) {
        if (c >= '0' && c <= '9') {
            current = current * 10 + (c - '0');
            in_number = true;
        }
        else if (in_number) {
            numbers.push_back(current);
            current = 0;
            in_number = false;
            if (c == '-') break;
        }
    }
    if (in_number) numbers.push_back(current);
    return numbers;
}

static bool version_is_newer(const std::string& latest, const std::string& current) {
    const std::vector<int> a = parse_version_numbers(latest);
    const std::vector<int> b = parse_version_numbers(current);
    for (size_t i = 0; i < 3; ++i) {
        const int ai = i < a.size() ? a[i] : 0;
        const int bi = i < b.size() ? b[i] : 0;
        if (ai != bi) return ai > bi;
    }
    return false;
}

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#define S2S_WIDEN2(x) L##x
#define S2S_WIDEN(x) S2S_WIDEN2(x)
static std::string fetch_github_release_json() {
    std::string body;
    HINTERNET session = WinHttpOpen(L"totalwar-script-converter/" S2S_WIDEN(SCRIPT2SQUIRREL_VERSION),
                                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return body;
    HINTERNET connection = WinHttpConnect(session, S2S_WIDEN(SCRIPT2SQUIRREL_API_HOST), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) { WinHttpCloseHandle(session); return body; }
    HINTERNET request = WinHttpOpenRequest(connection, L"GET",
                                           S2S_WIDEN(SCRIPT2SQUIRREL_API_PATH), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (request) {
        const wchar_t* headers = L"User-Agent: totalwar-script-converter\r\nAccept: application/vnd.github+json\r\n";
        if (WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr)) {
            char buffer[8192];
            DWORD read = 0;
            while (WinHttpReadData(request, buffer, sizeof(buffer), &read) && read > 0) {
                body.append(buffer, read);
                if (body.size() > 256 * 1024) break;
            }
        }
        WinHttpCloseHandle(request);
    }
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return body;
}
#else
static std::string fetch_github_release_json() {
    const std::string url = "https://" SCRIPT2SQUIRREL_API_HOST SCRIPT2SQUIRREL_API_PATH;
    const std::string commands[] = {
        "curl -fsSL --max-time 8 -H 'User-Agent: totalwar-script-converter' -H 'Accept: application/vnd.github+json' '" + url + "' 2>/dev/null",
        "wget -qO- --timeout=8 --header='User-Agent: totalwar-script-converter' '" + url + "' 2>/dev/null",
    };
    for (const std::string& command : commands) {
        FILE* pipe = popen(command.c_str(), "r");
        if (!pipe) continue;
        std::string body;
        char buffer[4096];
        size_t n = 0;
        while ((n = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
            body.append(buffer, n);
            if (body.size() > 256 * 1024) break;
        }
        pclose(pipe);
        if (!body.empty()) return body;
    }
    return {};
}
#endif

static UpdateCheck check_for_updates() {
    UpdateCheck result;
    const std::string json = fetch_github_release_json();
    if (json.empty()) {
        result.error = "could not reach GitHub (no curl/wget/network?)";
        return result;
    }
    const std::string key = "\"tag_name\"";
    size_t pos = json.find(key);
    if (pos == std::string::npos) {
        result.error = "release JSON did not contain tag_name";
        return result;
    }
    pos = json.find(':', pos + key.size());
    if (pos == std::string::npos) {
        result.error = "malformed release JSON";
        return result;
    }
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) {
        result.error = "malformed release JSON";
        return result;
    }
    const size_t end = json.find('"', pos + 1);
    if (end == std::string::npos) {
        result.error = "malformed release JSON";
        return result;
    }
    result.latest = json.substr(pos + 1, end - pos - 1);
    result.ok = true;
    result.newer = version_is_newer(result.latest, SCRIPT2SQUIRREL_VERSION);
    result.url = SCRIPT2SQUIRREL_RELEASE_URL;
    return result;
}

static std::string format_update_check(const UpdateCheck& update) {
    if (!update.ok) {
        return "update check failed: " + update.error;
    }
    if (update.newer) {
        return "update available: " + update.latest + " (you have " SCRIPT2SQUIRREL_VERSION ") - " + update.url;
    }
    return "up to date: " SCRIPT2SQUIRREL_VERSION " (latest " + update.latest + ")";
}

// ---------------------------------------------------------------------------
// Tokenizer / comment stripping / file reading
// ---------------------------------------------------------------------------

static std::vector<std::string> tokenize_line(std::string_view line) {
    // Python: re.findall(r'"(?:\\.|[^"])*"|\S+', line)
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (c == '"') {
            size_t j = i + 1;
            while (j < line.size()) {
                if (line[j] == '\\' && j + 1 < line.size()) {
                    j += 2;
                    continue;
                }
                if (line[j] == '"') {
                    ++j;
                    break;
                }
                ++j;
            }
            out.emplace_back(line.substr(i, j - i));
            i = j;
        }
        else {
            size_t j = i;
            while (j < line.size() && !std::isspace(static_cast<unsigned char>(line[j]))) {
                ++j;
            }
            out.emplace_back(line.substr(i, j - i));
            i = j;
        }
    }
    return out;
}

struct Line {
    int number = 0;
    std::string text;
    // All lines from one file share this path (no per-line path copies).
    std::shared_ptr<const std::string> file;
};

static std::string strip_comment(std::string_view raw) {
    bool in_str = false;
    std::string code;
    for (size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (c == '"') {
            in_str = !in_str;
            code.push_back(c);
        }
        else if (c == ';' && !in_str) {
            return trim(code);
        }
        else {
            code.push_back(c);
        }
    }
    return trim(code);
}

static std::vector<Line> read_lines(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path.string());
    }
    std::vector<Line> lines;
    const auto file_holder = std::make_shared<const std::string>(path.string());
    std::string raw;
    int number = 0;
    while (std::getline(in, raw)) {
        ++number;
        if (!raw.empty() && raw.back() == '\r') {
            raw.pop_back();
        }
        std::string code = strip_comment(raw);
        if (!code.empty()) {
            lines.push_back(Line{number, std::move(code), file_holder});
        }
    }
    return lines;
}

// ---------------------------------------------------------------------------
// AST
// ---------------------------------------------------------------------------

struct Command {
    Line line;
    std::string name;
    std::string args;
    std::vector<Line> block;
};

struct Block;

struct Node {
    enum class Kind { Command, Block } kind = Kind::Command;
    Command command;
    std::shared_ptr<Block> block;

    static Node make_command(Command c) {
        Node n;
        n.kind = Kind::Command;
        n.command = std::move(c);
        return n;
    }
    static Node make_block(std::shared_ptr<Block> b) {
        Node n;
        n.kind = Kind::Block;
        n.block = std::move(b);
        return n;
    }
};

struct Condition {
    Line line;
    std::string text;
};

struct Block {
    std::string kind;  // script / monitor / while / if / for
    Line line;
    std::string header;
    std::vector<Condition> conditions;
    std::vector<Node> commands;
    bool negated = false;
    bool holding = false;
    std::string for_header;
    std::shared_ptr<Block> else_block;
};

struct ParseError : std::runtime_error {
    explicit ParseError(const std::string& what) : std::runtime_error(what) {}
};

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

static const std::unordered_set<std::string> BLOCK_ENDS = {
    "end_script", "end_monitor", "end_while", "end_if", "end_for"};
static const std::unordered_set<std::string> OPENERS = {
    "script", "monitor_event", "monitor_conditions", "while", "while_not",
    "holding_while", "if", "if_not", "for_each"};
static const std::unordered_set<std::string> BLOCK_COMMANDS = {
    "spawn_army", "spawn_character", "spawn_character_child", "historic_event",
    "create_unit", "move", "reposition_character", "set_event_counter",
    "spawn_battle", "capture_settlement", "create_mission"};
static const std::unordered_set<std::string> CONDITION_HEADS = {
    "factiontype", "factionisalive", "i_comparecounter", "i_counter", "trait",
    "attribute", "isalive", "i_settlementowner", "settlementname", "i_buildingexists",
    "i_buildingqueued", "i_unitcount", "i_characterlocal", "i_inbattle", "i_wonbattle",
    "i_capture", "i_ismarried", "i_femalerecord", "i_agent", "i_network", "i_culture",
    "i_faction", "i_settlementlevel", "i_region", "i_leader", "i_senate", "i_loyalty",
    "i_turnnumber", "i_year", "i_season", "i_isfactionalive", "career", "militaryservice",
    "i_hasancillary", "i_hasoffice", "i_issettlementowner", "i_isally", "i_war",
    "diplomacy", "i_treasury", "i_numunits", "i_numbuildings", "i_army", "i_navy",
    "i_trait", "i_ancillary", "i_eventcounter", "test", "not", "and", "or",
    "i_isplayerturn", "i_settlementowner", "settlementbuildingexists"};

static std::string block_end_kind(const std::string& end) {
    if (end == "end_script") return "script";
    if (end == "end_monitor") return "monitor";
    if (end == "end_while") return "while";
    if (end == "end_if") return "if";
    if (end == "end_for") return "for";
    return "";
}

class Parser {
public:
    explicit Parser(std::vector<Line> lines,
                    std::unordered_set<std::string> extra_condition_heads = {})
        : m_lines(std::move(lines)), m_condition_heads(CONDITION_HEADS) {
        for (const auto& head : extra_condition_heads) {
            m_condition_heads.insert(lower_ascii(head));
        }
    }

    std::shared_ptr<Block> parse() {
        auto root = std::make_shared<Block>();
        root->kind = "script";
        root->line = Line{0, "script", nullptr};
        const Line* first = peek();
        if (first != nullptr) {
            const auto words = tokenize_line(first->text);
            if (!words.empty() && lower_ascii(words[0]) == "script") {
                root->line = take();
            }
        }
        const std::string kind = parse_into(*root);
        if (!kind.empty() && kind != "end_script") {
            throw ParseError("line " + std::to_string(root->line.number) + ": script closed by " + kind);
        }
        if (peek() != nullptr) {
            throw ParseError("line " + std::to_string(peek()->number) + ": text after end_script");
        }
        return root;
    }

private:
    const Line* peek() const { return m_pos < m_lines.size() ? &m_lines[m_pos] : nullptr; }

    Line take() {
        Line line = std::move(m_lines[m_pos]);
        ++m_pos;
        return line;
    }

    bool looks_like_condition(const std::string& text) const {
        const auto words = tokenize_line(text);
        if (words.empty()) {
            return false;
        }
        const std::string first = lower_ascii(words[0]);
        return m_condition_heads.count(first) != 0;
    }

    std::pair<std::string, std::string> split_command(const std::string& text) {
        const auto words = tokenize_line(text);
        if (words.empty()) {
            return {"", ""};
        }
        return {words[0], trim(std::string_view(text).substr(words[0].size()))};
    }

    std::vector<Line> read_brace_block() {
        int depth = 0;
        std::vector<Line> out;
        while (true) {
            const Line* line = peek();
            if (line == nullptr) {
                throw ParseError("unterminated { ... } block");
            }
            Line taken = take();
            const int opens = static_cast<int>(std::count(taken.text.begin(), taken.text.end(), '{'));
            const int closes = static_cast<int>(std::count(taken.text.begin(), taken.text.end(), '}'));
            depth += opens - closes;
            if (depth == 1 && trim(taken.text) == "{") {
                continue;
            }
            if (depth == 0) {
                const std::string inner = trim(taken.text);
                if (!inner.empty() && inner != "}") {
                    out.push_back(Line{taken.number, inner, taken.file});
                }
                break;
            }
            out.push_back(taken);
        }
        return out;
    }

    std::string parse_into(Block& block) {
        while (true) {
            const Line* line = peek();
            if (line == nullptr) {
                if (block.kind != "script") {
                    throw ParseError("unterminated " + block.kind + " block started at line " +
                                     std::to_string(block.line.number));
                }
                return "";
            }
            const auto words = tokenize_line(line->text);
            const std::string head = words.empty() ? "" : words[0];

            if (BLOCK_ENDS.count(head) != 0) {
                take();
                return head;
            }
            if (head == "else") {
                return "else";
            }
            if (OPENERS.count(head) != 0 && head != "script") {
                const Line header_line = take();
                auto child = std::make_shared<Block>();
                child->kind = (head == "monitor_event" || head == "monitor_conditions") ? "monitor"
                              : (head == "for_each") ? "for"
                              : (head == "while" || head == "while_not" || head == "holding_while") ? "while"
                              : (head == "if" || head == "if_not") ? "if"
                              : "script";
                child->line = header_line;
                child->negated = (head == "if_not" || head == "while_not");
                child->holding = (head == "holding_while");

                if (head == "for_each") {
                    child->for_header = trim(std::string_view(header_line.text).substr(head.size()));
                }
                else if (head == "monitor_event") {
                    if (words.size() < 2) {
                        throw ParseError("line " + std::to_string(header_line.number) +
                                         ": monitor_event without an event name");
                    }
                    child->header = words[1];
                    std::string rest = trim(std::string_view(header_line.text).substr(
                        std::strlen("monitor_event")));
                    if (rest.size() >= words[1].size()) {
                        rest = trim(std::string_view(rest).substr(words[1].size()));
                    }
                    if (!rest.empty()) {
                        child->conditions.push_back(Condition{header_line, rest});
                    }
                }
                else if (head == "monitor_conditions") {
                    const std::string rest =
                        trim(std::string_view(header_line.text).substr(std::strlen("monitor_conditions")));
                    if (!rest.empty()) {
                        child->conditions.push_back(Condition{header_line, rest});
                    }
                }
                else {
                    child->header =
                        trim(std::string_view(header_line.text).substr(head.size()));
                    if (!child->header.empty()) {
                        child->conditions.push_back(Condition{header_line, child->header});
                    }
                }

                std::string end = parse_into(*child);
                if (end == "else") {
                    if (child->kind != "if") {
                        throw ParseError("line " + std::to_string(header_line.number) +
                                         ": else outside if block");
                    }
                    const Line else_line = take();
                    auto else_block = std::make_shared<Block>();
                    else_block->kind = "else";
                    else_block->line = else_line;
                    child->else_block = else_block;
                    end = parse_into(*else_block);
                }
                if (BLOCK_ENDS.count(end) == 0) {
                    throw ParseError("line " + std::to_string(header_line.number) + ": " + block.kind +
                                     " block closed by " + end);
                }
                const std::string expected = child->kind == "monitor" ? "monitor" : child->kind;
                if (block_end_kind(end) != expected) {
                    throw ParseError("line " + std::to_string(header_line.number) + ": " + child->kind +
                                     " block closed by " + end);
                }
                block.commands.push_back(Node::make_block(child));
                continue;
            }
            if (OPENERS.count(head) != 0) {
                throw ParseError("line " + std::to_string(line->number) + ": nested 'script' is not valid");
            }

            if ((block.kind == "monitor" || block.kind == "if" || block.kind == "while") &&
                looks_like_condition(line->text)) {
                const Line taken = take();
                block.conditions.push_back(Condition{taken, taken.text});
                continue;
            }

            const Line taken = take();
            auto [name, args] = split_command(taken.text);
            Command cmd;
            cmd.line = taken;
            cmd.name = name;
            cmd.args = args;
            const Line* next = peek();
            if (next != nullptr && starts_with_ci(trim(next->text), "{")) {
                cmd.block = read_brace_block();
            }
            block.commands.push_back(Node::make_command(std::move(cmd)));
        }
    }

    std::vector<Line> m_lines;
    size_t m_pos = 0;
    std::unordered_set<std::string> m_condition_heads;
};


static fs::path resolve_case_insensitive(const fs::path& path) {
    if (fs::exists(path)) {
        return path;
    }
    const fs::path parent = path.parent_path();
    const fs::path name = path.filename();
    if (name.empty()) {
        return {};
    }
    const fs::path resolved_parent = resolve_case_insensitive(parent);
    if (resolved_parent.empty()) {
        return {};
    }
    std::error_code ec;
    for (fs::directory_iterator it(resolved_parent, ec), end; it != end && !ec; it.increment(ec)) {
        const std::string candidate = it->path().filename().string();
        if (lower_ascii(candidate) == lower_ascii(name.string())) {
            return it->path();
        }
    }
    return {};
}

static constexpr int MAX_INCLUDE_DEPTH = 8;

static std::vector<Line> expand_includes(const std::vector<Line>& lines, const fs::path& base_dir,
                                         std::vector<std::string>& included, int depth = 0) {
    if (depth > MAX_INCLUDE_DEPTH) {
        throw ParseError("include_script depth exceeded (" + std::to_string(MAX_INCLUDE_DEPTH) + ")");
    }
    std::vector<Line> out;
    for (const Line& line : lines) {
        const auto words = tokenize_line(line.text);
        if (!words.empty() && lower_ascii(words[0]) == "include_script") {
            std::string raw_path =
                strip_quotes(trim(std::string_view(line.text).substr(std::strlen("include_script"))));
            if (raw_path.empty()) {
                throw ParseError("line " + std::to_string(line.number) + ": include_script without a path");
            }
            std::replace(raw_path.begin(), raw_path.end(), '\\', '/');
            fs::path child_path = fs::path(raw_path);
            if (child_path.is_relative()) {
                child_path = base_dir / child_path;
            }
            child_path = child_path.lexically_normal();
            if (!fs::is_regular_file(child_path)) {
                const fs::path resolved = resolve_case_insensitive(child_path);
                if (!resolved.empty() && fs::is_regular_file(resolved)) {
                    child_path = resolved;
                }
                else {
                    throw ParseError("line " + std::to_string(line.number) +
                                     ": include_script file not found: " + raw_path);
                }
            }
            std::error_code ec;
            std::string rel = fs::relative(child_path, base_dir, ec).generic_string();
            if (ec) {
                rel = child_path.generic_string();
            }
            included.push_back(rel);
            std::vector<Line> child_lines = read_lines(child_path);
            if (!child_lines.empty() && lower_ascii(tokenize_line(child_lines.front().text).front()) == "script") {
                child_lines.erase(child_lines.begin());
            }
            if (!child_lines.empty() &&
                lower_ascii(tokenize_line(child_lines.back().text).front()) == "end_script") {
                child_lines.pop_back();
            }
            std::vector<Line> expanded =
                expand_includes(child_lines, child_path.parent_path(), included, depth + 1);
            out.insert(out.end(), expanded.begin(), expanded.end());
        }
        else {
            out.push_back(line);
        }
    }
    return out;
}

struct ParsedFile {
    std::shared_ptr<Block> root;
    int source_lines = 0;
    std::vector<std::string> included;
};

static ParsedFile parse_file(const fs::path& path,
                             const std::unordered_set<std::string>& extra_condition_heads = {}) {
    std::vector<std::string> included;
    std::vector<Line> raw = read_lines(path);
    std::vector<Line> lines = expand_includes(raw, fs::absolute(path).parent_path(), included);
    if (lines.empty()) {
        throw ParseError("empty script");
    }
    const int source_lines = static_cast<int>(lines.size());
    Parser parser(std::move(lines), extra_condition_heads);
    ParsedFile result;
    result.root = parser.parse();
    result.source_lines = source_lines;
    result.included = std::move(included);
    return result;
}

// ---------------------------------------------------------------------------
// Optional optimization pass (AST-level, semantics-preserving)
// ---------------------------------------------------------------------------

struct OptimizeStats {
    int dead_statements = 0;
    int empty_monitors = 0;
    int constant_ifs = 0;
    int trailing_returns = 0;
    int unused_counters = 0;
    int merged_monitors = 0;
};

static bool is_terminal_command(const Command& cmd) {
    const std::string name = lower_ascii(cmd.name);
    return name == "terminate_monitor" || name == "terminate_script" || name == "break" || name == "return";
}

static void optimize_block(Block& block, OptimizeStats& stats) {
    std::vector<Node> kept;
    kept.reserve(block.commands.size());
    bool terminated = false;
    for (Node& node : block.commands) {
        if (terminated) {
            ++stats.dead_statements;
            continue;
        }
        if (node.kind == Node::Kind::Command) {
            kept.push_back(std::move(node));
            if (is_terminal_command(kept.back().command)) {
                terminated = true;
            }
            continue;
        }
        Block& child = *node.block;
        optimize_block(child, stats);
        if (child.kind == "monitor" && child.commands.empty()) {
            ++stats.empty_monitors;
            continue;
        }
        if (child.kind == "if" && child.conditions.empty()) {
            ++stats.constant_ifs;
            if (child.negated) {
                continue; // if_not with no conditions is always false
            }
            for (Node& sub : child.commands) {
                kept.push_back(std::move(sub));
            }
            if (!child.commands.empty()) {
                const Node& last = child.commands.back();
                if (last.kind == Node::Kind::Command && is_terminal_command(last.command)) {
                    terminated = true;
                }
            }
            continue;
        }
        kept.push_back(std::move(node));
    }
    block.commands = std::move(kept);
    if (block.kind == "monitor" && !block.commands.empty()) {
        const Node& last = block.commands.back();
        if (last.kind == Node::Kind::Command && lower_ascii(last.command.name) == "return") {
            block.commands.pop_back();
            ++stats.trailing_returns;
        }
    }
}

// -- aggressive level -------------------------------------------------------

static bool contains_unsafe_for_merge(const Block& block) {
    for (const Node& node : block.commands) {
        if (node.kind == Node::Kind::Command) {
            const std::string name = lower_ascii(node.command.name);
            if (name == "terminate_monitor" || name == "terminate_script" || name == "return" || name == "break" ||
                name == "goto" || name == "set_label") {
                return true;
            }
        }
        else {
            if (node.block->kind == "monitor") {
                return true;
            }
            if (contains_unsafe_for_merge(*node.block)) {
                return true;
            }
        }
    }
    return false;
}

static std::string monitor_group_key(const Block& block) {
    std::string key = block.header;
    key.push_back('\x1f');
    for (const Condition& condition : block.conditions) {
        key += trim(condition.text);
        key.push_back('\x1e');
    }
    return key;
}

static void merge_duplicate_monitors(Block& block, OptimizeStats& stats) {
    for (Node& node : block.commands) {
        if (node.kind == Node::Kind::Block) {
            merge_duplicate_monitors(*node.block, stats);
        }
    }
    std::map<std::string, std::vector<Block*>> groups;
    std::vector<std::string> order;
    for (Node& node : block.commands) {
        if (node.kind == Node::Kind::Block && node.block->kind == "monitor") {
            const std::string key = monitor_group_key(*node.block);
            if (groups.find(key) == groups.end()) {
                order.push_back(key);
            }
            groups[key].push_back(node.block.get());
        }
    }
    std::unordered_set<const Block*> removed;
    for (const std::string& key : order) {
        std::vector<Block*>& group = groups[key];
        if (group.size() < 2) {
            continue;
        }
        bool unsafe = false;
        for (Block* monitor : group) {
            if (contains_unsafe_for_merge(*monitor)) {
                unsafe = true;
                break;
            }
        }
        if (unsafe) {
            continue;
        }
        Block* target = group[0];
        for (size_t i = 1; i < group.size(); ++i) {
            for (Node& sub : group[i]->commands) {
                target->commands.push_back(std::move(sub));
            }
            removed.insert(group[i]);
            ++stats.merged_monitors;
        }
    }
    if (!removed.empty()) {
        std::vector<Node> kept;
        for (Node& node : block.commands) {
            if (node.kind == Node::Kind::Block && removed.count(node.block.get()) != 0) {
                continue;
            }
            kept.push_back(std::move(node));
        }
        block.commands = std::move(kept);
    }
}

static bool contains_word_ci(const std::string& text, const std::string& word) {
    if (word.empty()) {
        return false;
    }
    const std::string lower_text = lower_ascii(text);
    const std::string lower_word = lower_ascii(word);
    size_t pos = 0;
    while ((pos = lower_text.find(lower_word, pos)) != std::string::npos) {
        const bool prev_ok = pos == 0 || !(std::isalnum(static_cast<unsigned char>(lower_text[pos - 1])) ||
                                           lower_text[pos - 1] == '_');
        const size_t end = pos + lower_word.size();
        const bool next_ok = end >= lower_text.size() || !(std::isalnum(static_cast<unsigned char>(lower_text[end])) ||
                                                           lower_text[end] == '_');
        if (prev_ok && next_ok) {
            return true;
        }
        ++pos;
    }
    return false;
}

static void drop_unused_counters(Block& block, OptimizeStats& stats) {
    std::vector<Command*> declarations;
    std::vector<std::string> texts;

    std::function<void(Block&)> walk = [&](Block& blk) {
        for (Node& node : blk.commands) {
            if (node.kind == Node::Kind::Command) {
                if (lower_ascii(node.command.name) == "declare_counter") {
                    declarations.push_back(&node.command);
                }
                else {
                    texts.push_back(node.command.name);
                    texts.push_back(node.command.args);
                    for (const Line& line : node.command.block) {
                        texts.push_back(line.text);
                    }
                }
            }
            else {
                texts.push_back(node.block->header);
                for (const Condition& condition : node.block->conditions) {
                    texts.push_back(condition.text);
                }
                walk(*node.block);
            }
        }
    };
    walk(block);

    std::unordered_set<const Command*> unused;
    for (Command* declaration : declarations) {
        const auto words = split_words(declaration->args);
        if (words.empty()) {
            continue;
        }
        bool used = false;
        for (const std::string& text : texts) {
            if (contains_word_ci(text, words[0])) {
                used = true;
                break;
            }
        }
        if (!used) {
            unused.insert(declaration);
            ++stats.unused_counters;
        }
    }
    if (!unused.empty()) {
        std::function<void(Block&)> prune = [&](Block& blk) {
            std::vector<Node> kept;
            for (Node& node : blk.commands) {
                if (node.kind == Node::Kind::Command && unused.count(&node.command) != 0) {
                    continue;
                }
                if (node.kind == Node::Kind::Block) {
                    prune(*node.block);
                }
                kept.push_back(std::move(node));
            }
            blk.commands = std::move(kept);
        };
        prune(block);
    }
}

static void apply_optimizations(Block& root, OptimizeStats& stats, int level) {
    if (level <= 0) {
        return;
    }
    optimize_block(root, stats);
    if (level >= 2) {
        merge_duplicate_monitors(root, stats);
        drop_unused_counters(root, stats);
    }
}

// ---------------------------------------------------------------------------
// Monitor-template/factoring analysis (report only; does not modify output)
// ---------------------------------------------------------------------------

struct FactorParam {
    std::string name;
    std::vector<std::string> values;
};

struct FactorGroup {
    std::string event_name;
    std::vector<int> monitor_lines;
    std::vector<FactorParam> parameters;
    std::vector<std::string> template_lines;
};

struct FactorSlot {
    int line = 0;
    int start = 0;
    int end = 0;
};

struct FactorEntry {
    const Block* monitor = nullptr;
    std::vector<std::string> lines;
    std::vector<FactorSlot> slots;
    std::vector<std::string> values;
    int condition_count = 0;
};

static std::pair<std::string, std::vector<std::pair<int, int>>> component_shape(const std::string& text,
                                                                               bool keep_first_atom) {
    static const std::regex atom_re("[A-Za-z0-9_]+");
    std::string shape;
    std::vector<std::pair<int, int>> spans;
    int pos = 0;
    int idx = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), atom_re), end; it != end; ++it, ++idx) {
        const int start = static_cast<int>(it->position());
        const int finish = start + static_cast<int>(it->length());
        shape += text.substr(static_cast<size_t>(pos), static_cast<size_t>(start - pos));
        if (keep_first_atom && idx == 0) {
            shape += it->str();
        }
        else {
            shape += "#";
            spans.emplace_back(start, finish);
        }
        pos = finish;
    }
    shape += text.substr(static_cast<size_t>(pos));
    return {shape, spans};
}

static bool monitor_factor_lines(const Block& monitor, FactorEntry& entry) {
    std::string first;
    if (!monitor.header.empty()) {
        first = "monitor_event " + monitor.header;
    }
    else if (starts_with_ci(trim(monitor.line.text), "monitor_conditions")) {
        first = "monitor_conditions";
    }
    else {
        return false;
    }
    std::vector<std::string> lines;
    lines.push_back(first);
    for (const Condition& condition : monitor.conditions) {
        lines.push_back(condition.text);
    }
    entry.condition_count = static_cast<int>(monitor.conditions.size());
    for (const Node& node : monitor.commands) {
        if (node.kind != Node::Kind::Command || !node.command.block.empty()) {
            return false;
        }
        std::string line = node.command.name;
        if (!node.command.args.empty()) {
            line += " " + node.command.args;
        }
        lines.push_back(line);
    }
    entry.monitor = &monitor;
    entry.lines = std::move(lines);
    return true;
}

static void collect_factor_entries(const Block& block, std::vector<FactorEntry>& entries,
                                   std::vector<std::string>& keys) {
    for (const Node& node : block.commands) {
        if (node.kind != Node::Kind::Block) {
            continue;
        }
        collect_factor_entries(*node.block, entries, keys);
        if (node.block->kind != "monitor") {
            continue;
        }
        FactorEntry entry;
        if (!monitor_factor_lines(*node.block, entry)) {
            continue;
        }
        std::string shape = "E:" + entry.lines[0];
        std::vector<FactorSlot> slots;
        std::vector<std::string> values;
        for (size_t i = 1; i < entry.lines.size(); ++i) {
            const bool is_condition = static_cast<int>(i) <= entry.condition_count;
            auto [component, spans] = component_shape(entry.lines[i], true);
            shape += "|" + std::string(is_condition ? "C:" : "M:") + component;
            for (const auto& [start, finish] : spans) {
                slots.push_back(FactorSlot{static_cast<int>(i), start, finish});
                values.push_back(entry.lines[i].substr(static_cast<size_t>(start),
                                                       static_cast<size_t>(finish - start)));
            }
        }
        entry.slots = std::move(slots);
        entry.values = std::move(values);
        entries.push_back(std::move(entry));
        keys.push_back(std::move(shape));
    }
}

static std::vector<FactorGroup> suggest_factoring(const Block& root) {
    std::vector<FactorEntry> entries;
    std::vector<std::string> keys;
    collect_factor_entries(root, entries, keys);

    std::map<std::string, std::vector<size_t>> grouped;
    std::vector<std::string> order;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (grouped.find(keys[i]) == grouped.end()) {
            order.push_back(keys[i]);
        }
        grouped[keys[i]].push_back(i);
    }

    std::vector<FactorGroup> groups;
    for (const std::string& key : order) {
        const std::vector<size_t>& indices = grouped[key];
        if (indices.size() < 2) {
            continue;
        }
        const FactorEntry& first = entries[indices[0]];
        const size_t slot_count = first.values.size();
        if (slot_count == 0) {
            continue;
        }
        std::vector<size_t> varying;
        for (size_t slot = 0; slot < slot_count; ++slot) {
            bool differs = false;
            for (size_t i = 1; i < indices.size(); ++i) {
                if (entries[indices[i]].values[slot] != first.values[slot]) {
                    differs = true;
                    break;
                }
            }
            if (differs) {
                varying.push_back(slot);
            }
        }
        if (varying.empty() || varying.size() > 8) {
            continue;
        }
        FactorGroup group;
        group.event_name = first.monitor->header.empty() ? "monitor_conditions" : first.monitor->header;
        for (size_t i : indices) {
            group.monitor_lines.push_back(entries[i].monitor->line.number);
        }
        std::map<std::vector<std::string>, std::string> seen_vectors;
        std::map<size_t, std::string> slot_param;
        for (size_t slot : varying) {
            std::vector<std::string> vector;
            for (size_t i : indices) {
                vector.push_back(entries[i].values[slot]);
            }
            auto found = seen_vectors.find(vector);
            if (found == seen_vectors.end()) {
                const std::string name = "p" + std::to_string(group.parameters.size());
                seen_vectors.emplace(vector, name);
                group.parameters.push_back(FactorParam{name, vector});
                slot_param[slot] = name;
            }
            else {
                slot_param[slot] = found->second;
            }
        }
        group.template_lines = first.lines;
        struct Replacement {
            int line;
            int start;
            int end;
            std::string name;
        };
        std::vector<Replacement> replacements;
        for (size_t slot = 0; slot < first.slots.size(); ++slot) {
            auto found = slot_param.find(slot);
            if (found == slot_param.end()) {
                continue;
            }
            replacements.push_back(Replacement{first.slots[slot].line, first.slots[slot].start,
                                               first.slots[slot].end, found->second});
        }
        std::sort(replacements.begin(), replacements.end(), [](const Replacement& a, const Replacement& b) {
            if (a.line != b.line) return a.line > b.line;
            return a.start > b.start;
        });
        for (const Replacement& replacement : replacements) {
            std::string& line = group.template_lines[static_cast<size_t>(replacement.line)];
            line = line.substr(0, static_cast<size_t>(replacement.start)) + "{" + replacement.name + "}" +
                   line.substr(static_cast<size_t>(replacement.end));
        }
        groups.push_back(std::move(group));
    }
    return groups;
}

static std::vector<FactorGroup> suggest_factoring_file(const fs::path& path) {
    ParsedFile parsed = parse_file(path);
    return suggest_factoring(*parsed.root);
}

static std::string format_factoring(const std::vector<FactorGroup>& groups) {
    if (groups.empty()) {
        return "factoring: no parameterizable monitor groups found";
    }
    size_t monitors = 0;
    for (const FactorGroup& group : groups) {
        monitors += group.monitor_lines.size();
    }
    std::string out = "factoring: " + std::to_string(groups.size()) + " candidate group(s); " +
                      std::to_string(monitors) + " monitors";
    int index = 1;
    for (const FactorGroup& group : groups) {
        out += "\n  group " + std::to_string(index++) + ": " + group.event_name + ", " +
               std::to_string(group.monitor_lines.size()) + " monitors (lines ";
        for (size_t i = 0; i < group.monitor_lines.size(); ++i) {
            if (i) out += ", ";
            out += std::to_string(group.monitor_lines[i]);
        }
        out += "), " + std::to_string(group.parameters.size()) + " parameter(s)";
        for (const FactorParam& param : group.parameters) {
            out += "\n    " + param.name + " = ";
            for (size_t i = 0; i < param.values.size(); ++i) {
                if (i) out += ", ";
                out += param.values[i];
            }
        }
        out += "\n    template:";
        for (const std::string& line : group.template_lines) {
            out += "\n      " + line;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Emitter
// ---------------------------------------------------------------------------

struct ReportItem {
    int line = 0;
    std::string reason;
    std::string text;
};

struct SqToken {
    std::string kind;
    std::string raw;
};

struct SqLiteral {
    int line = 0;
    int start = 0;
    int end = 0;
    std::string raw;
    std::string kind;
};

struct FactorMonitorCode {
    const Block* monitor = nullptr;
    std::vector<std::string> lines;
    std::vector<SqLiteral> literals;
    std::string skeleton;
    std::string event;
    int condition_count = 0;
    int command_count = 0;
};

static std::vector<SqToken> tokenize_squirrel_line(const std::string& line) {
    std::vector<SqToken> tokens;
    size_t i = 0;
    const size_t n = line.size();
    while (i < n) {
        const char c = line[i];
        if (c == ' ' || c == '\t') {
            const size_t b = i;
            while (i < n && (line[i] == ' ' || line[i] == '\t')) ++i;
            tokens.push_back(SqToken{"ws", line.substr(b, i - b)});
            continue;
        }
        if (i + 1 < n && line[i] == '/' && line[i + 1] == '/') {
            break;
        }
        if (c == '"') {
            const size_t b = i;
            ++i;
            while (i < n) {
                if (line[i] == '\\' && i + 1 < n) {
                    i += 2;
                    continue;
                }
                if (line[i] == '"') {
                    ++i;
                    break;
                }
                ++i;
            }
            tokens.push_back(SqToken{"str", line.substr(b, i - b)});
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '-' && i + 1 < n && std::isdigit(static_cast<unsigned char>(line[i + 1])))) {
            const size_t b = i;
            ++i;
            while (i < n && (std::isdigit(static_cast<unsigned char>(line[i])) || line[i] == '.')) ++i;
            tokens.push_back(SqToken{"num", line.substr(b, i - b)});
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const size_t b = i;
            ++i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
            tokens.push_back(SqToken{"ident", line.substr(b, i - b)});
            continue;
        }
        tokens.push_back(SqToken{"punct", std::string(1, c)});
        ++i;
    }
    return tokens;
}

static bool parse_generated_monitor(const std::string& text, FactorMonitorCode& out) {
    std::vector<std::string> lines;
    std::string line;
    std::istringstream in(text);
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    if (!text.empty() && text.back() == '\n' && !lines.empty()) {
        // getline already produced the final empty line? keep behaviour aligned with split()
    }
    std::string skeleton;
    std::vector<SqLiteral> literals;
    for (size_t li = 0; li < lines.size(); ++li) {
        size_t pos = 0;
        for (const SqToken& token : tokenize_squirrel_line(lines[li])) {
            if (token.kind == "str" || token.kind == "num") {
                const size_t start = lines[li].find(token.raw, pos);
                if (start == std::string::npos) return false;
                literals.push_back(SqLiteral{static_cast<int>(li), static_cast<int>(start),
                                             static_cast<int>(start + token.raw.size()), token.raw, token.kind});
                pos = start + token.raw.size();
                skeleton += "L" + token.kind + "\x1f";
            }
            else {
                skeleton += token.kind + ":" + token.raw + "\x1f";
            }
        }
        skeleton += "\x1e";
    }
    out.lines = std::move(lines);
    out.literals = std::move(literals);
    out.skeleton = std::move(skeleton);
    return true;
}

class Emitter {
public:
    Emitter(std::string source_name, bool source_lines, std::ostream& out, bool factor_monitors = false)
        : m_source_name(std::move(source_name)), m_source_lines(source_lines), m_out(out),
          m_factor_monitors(factor_monitors) {}

    void emit_file(const std::shared_ptr<Block>& root) {
        emit("// Generated by totalwar-script-converter from " + basename_of(m_source_name));
        emit("// Structure is preserved; unmapped conditions/commands go through");
        emit("// campaign_script_compat.nut and are listed in the conversion report.");
        emit("// for_each/while_not/holding_while/include_script are lowered; goto/set_label");
        emit("// go through control-flow shims and are reported.");
        emit("local CS = import(\"campaign_script_compat.nut\");");
        emit();
        for (const Node& node : root->commands) {
            if (node.kind == Node::Kind::Command && lower_ascii(node.command.name) == "declare_counter") {
                const auto words = split_words(node.command.args);
                if (!words.empty()) {
                    emit("CS.declareCounterPersistent(" + sq_string(words[0]) + ");");
                }
            }
        }
        bool any_declare = false;
        for (const Node& node : root->commands) {
            if (node.kind == Node::Kind::Command && lower_ascii(node.command.name) == "declare_counter") {
                any_declare = true;
                break;
            }
        }
        if (any_declare) {
            emit();
        }
        if (m_factor_monitors) {
            build_factor_plan(*root);
            for (const std::string& helper : m_factor_helpers) {
                emit(helper);
            }
            if (!m_factor_helpers.empty()) {
                emit();
            }
        }
        emit_block(*root);
        emit();
        emit("return {};");
    }

    int output_lines() const { return m_output_lines; }

    int condition_count() const { return m_condition_count; }
    int command_count() const { return m_command_count; }
    int monitor_count() const { return m_monitor_count; }
    int factor_helpers() const { return m_factor_helper_count; }
    int factor_monitors() const { return m_factor_monitor_count; }
    const std::vector<ReportItem>& report() const { return m_report; }

private:
    void emit(const std::string& text = "") {
        std::string line(static_cast<size_t>(m_indent) * 4, ' ');
        line += text;
        line.push_back('\n');
        m_out.write(line.data(), static_cast<std::streamsize>(line.size()));
        ++m_output_lines;
    }

    void note(const Line& line, const std::string& reason, const std::string& text) {
        m_report.push_back(ReportItem{line.number, reason, text});
    }

    static const std::regex& cached_regex(const std::string& pattern) {
        static std::map<std::string, std::regex> cache;
        auto it = cache.find(pattern);
        if (it != cache.end()) {
            return it->second;
        }
        auto [inserted, ok] = cache.emplace(pattern, std::regex(pattern, std::regex::ECMAScript | std::regex::icase));
        (void)ok;
        return inserted->second;
    }

    static std::optional<std::smatch> match_ci(const std::string& text, const std::string& pattern) {
        std::smatch m;
        if (std::regex_search(text, m, cached_regex(pattern), std::regex_constants::match_continuous)) {
            return m;
        }
        return std::nullopt;
    }

    std::string condition_expr(Condition cond, const std::string& ctx = "ctx") {
        ++m_condition_count;
        std::string text = trim(cond.text);
        bool neg = false;
        while (starts_with_ci(text, "not ")) {
            neg = !neg;
            text = trim(std::string_view(text).substr(4));
        }
        std::string expr;
        bool mapped = false;

        const std::string low = lower_ascii(text);
        auto prefix = [&](const char* p) { return low.compare(0, std::strlen(p), p) == 0; };

        if (prefix("factiontype")) {
            if (auto m = match_ci(text, R"(factiontype\s+(\w+))")) {
                expr = "(CS.factionType(" + ctx + ") == " + sq_string((*m)[1].str()) + ")";
                mapped = true;
            }
        }
        else if (prefix("i_comparecounter")) {
            if (auto m = match_ci(text, R"(i_comparecounter\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[2].str();
                if (op == "=") op = "==";
                expr = "CS.compareCounter(" + sq_string((*m)[1].str()) + ", " + sq_string(op) + ", " +
                       (*m)[3].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("trait")) {
            if (auto m = match_ci(text, R"(trait\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[2].str();
                if (op == "=") op = "==";
                expr = "CS.trait(" + ctx + ", " + sq_string((*m)[1].str()) + ", " + sq_string(op) + ", " +
                       (*m)[3].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("i_turnnumber")) {
            if (auto m = match_ci(text, R"(i_turnnumber\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[1].str();
                if (op == "=") op = "==";
                expr = "CS.compareTurn(" + ctx + ", " + sq_string(op) + ", " + (*m)[2].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("i_year")) {
            if (auto m = match_ci(text, R"(i_year\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[1].str();
                if (op == "=") op = "==";
                expr = "CS.compareYear(" + ctx + ", " + sq_string(op) + ", " + (*m)[2].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("eventcounter") || prefix("i_eventcounter")) {
            if (auto m = match_ci(text, R"((?:i_)?eventcounter\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[2].str();
                if (op == "=") op = "==";
                expr = "CS.compareEventCounter(" + ctx + ", " + sq_string((*m)[1].str()) + ", " +
                       sq_string(op) + ", " + (*m)[3].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("settlementname")) {
            if (auto m = match_ci(text, R"(settlementname\s+(.+))")) {
                expr = "CS.settlementIs(" + ctx + ", " + sq_string(trim((*m)[1].str())) + ")";
                mapped = true;
            }
        }
        else if (prefix("buildingname")) {
            if (auto m = match_ci(text, R"(buildingname\s+(.+))")) {
                expr = "CS.buildingIs(" + ctx + ", " + sq_string(trim((*m)[1].str())) + ")";
                mapped = true;
            }
        }
        else if (prefix("factionisalive")) {
            if (auto m = match_ci(text, R"(factionisalive\s+(\w+))")) {
                expr = "CS.factionIsAlive(" + ctx + ", " + sq_string((*m)[1].str()) + ")";
                mapped = true;
            }
        }
        else if (prefix("i_isplayerTurn") || prefix("i_isplayerturn")) {
            mapped = true;
            expr = "CS.isPlayerTurn(" + ctx + ")";
        }
        else if (prefix("i_treasury")) {
            if (auto m = match_ci(text, R"(i_treasury\s*(<=|>=|==|!=|<|>|=)\s*(\S+))")) {
                std::string op = (*m)[1].str();
                if (op == "=") op = "==";
                expr = "CS.compareTreasury(" + ctx + ", " + sq_string(op) + ", " + (*m)[2].str() + ")";
                mapped = true;
            }
        }
        else if (prefix("i_settlementowner")) {
            if (auto m = match_ci(text, R"(i_settlementowner\s+(\S+)\s+(\S+))")) {
                expr = "CS.settlementOwner(" + ctx + ", " + sq_string((*m)[1].str()) + ", " +
                       sq_string((*m)[2].str()) + ")";
                mapped = true;
            }
        }
        else if (prefix("settlementbuildingexists")) {
            if (auto m = match_ci(text, R"(settlementbuildingexists\s*(<=|>=|==|!=|<|>|=)?\s*(\S+))")) {
                std::string op = (*m)[1].matched ? (*m)[1].str() : ">=";
                if (op == "=") op = "==";
                expr = "CS.settlementBuildingExists(" + ctx + ", " + sq_string((*m)[2].str()) + ", " +
                       sq_string(op) + ")";
                mapped = true;
            }
        }
        if (!mapped) {
            expr = "CS.condition(" + ctx + ", " + sq_string(text) + ")";
            note(cond.line, "unmapped-condition", text);
        }
        if (neg) {
            return "!(" + expr + ")";
        }
        return expr;
    }

    std::string combine_conditions(const std::vector<Condition>& conditions) {
        std::vector<std::pair<std::string, std::string>> parts;
        for (const Condition& cond : conditions) {
            std::string text = trim(cond.text);
            std::string joiner;
            if (starts_with_ci(text, "and ")) {
                joiner = "and";
                text = trim(std::string_view(text).substr(4));
            }
            else if (starts_with_ci(text, "or ")) {
                joiner = "or";
                text = trim(std::string_view(text).substr(3));
            }
            parts.emplace_back(joiner, condition_expr(Condition{cond.line, text}));
        }
        if (parts.empty()) {
            return "true";
        }
        std::string expr = parts[0].second;
        for (size_t i = 1; i < parts.size(); ++i) {
            expr += " " + (parts[i].first.empty() ? std::string("and") : parts[i].first) + " " + parts[i].second;
        }
        return expr;
    }

    std::string command_statement(const Command& cmd) {
        ++m_command_count;
        const std::string name = lower_ascii(cmd.name);
        const std::string& args = cmd.args;
        if (name == "terminate_monitor") {
            return "return;";
        }
        if (name == "break") {
            return "break;";
        }
        if (name == "return") {
            return "return;";
        }
        if (name == "set_label") {
            const auto words = split_words(args);
            return "CS.setLabel(" + sq_string(words.empty() ? "" : words[0]) + ");";
        }
        if (name == "goto") {
            const auto words = split_words(args);
            note(cmd.line, "control-flow-goto", cmd.line.text);
            return "CS.goto(" + sq_string(words.empty() ? "" : words[0]) + ");";
        }
        if (name == "terminate_script") {
            return "CS.terminate(); return;";
        }
        if (name == "wait_monitors") {
            return "CS.waitMonitors();";
        }
        if (name == "declare_counter") {
            const auto words = split_words(args);
            if (!words.empty()) {
                return "CS.declareCounter(" + sq_string(words[0]) + ");";
            }
            return "CS.unsupportedCommand(" + sq_string(cmd.line.text) + ");";
        }
        if (name == "inc_counter" || name == "set_counter") {
            const auto words = split_words(args);
            const std::string fn = name == "inc_counter" ? "incCounter" : "setCounter";
            if (words.size() >= 2) {
                return "CS." + fn + "(" + sq_string(words[0]) + ", " + words[1] + ");";
            }
            return "CS.unsupportedCommand(" + sq_string(cmd.line.text) + ");";
        }
        if (name == "console_command") {
            return "CS.consoleCommand(" + sq_string(args) + ");";
        }
        if (name == "historic_event") {
            return "CS.historicEvent(" + sq_string(args) + ");";
        }
        if (name == "set_faction_standing") {
            const auto words = split_words(args);
            if (words.size() >= 3) {
                return "CS.setFactionStanding(" + sq_string(words[0]) + ", " + sq_string(words[1]) + ", " +
                       words[2] + ");";
            }
        }
        if (name == "kill_character") {
            const auto words = split_words(args);
            if (!words.empty()) {
                return "CS.killCharacter(" + sq_string(words[0]) + ");";
            }
        }
        if (name == "set_event_counter") {
            const auto words = split_words(args);
            if (words.size() >= 2) {
                return "CS.setEventCounter(" + sq_string(words[0]) + ", " + words[1] + ");";
            }
        }
        if (name == "give_trait") {
            const auto words = split_words(args);
            if (words.size() >= 3) {
                return "CS.giveTrait(" + sq_string(words[0]) + ", " + sq_string(words[1]) + ", " + words[2] +
                       ");";
            }
        }
        if (BLOCK_COMMANDS.count(name) != 0 && !cmd.block.empty()) {
            std::string fields;
            for (size_t i = 0; i < cmd.block.size(); ++i) {
                if (i != 0) {
                    fields += ", ";
                }
                fields += sq_string(cmd.block[i].text);
            }
            return "CS.commandBlock(" + sq_string(name) + ", { " + fields + " });";
        }
        if (!cmd.block.empty()) {
            std::string fields;
            for (size_t i = 0; i < cmd.block.size(); ++i) {
                if (i != 0) {
                    fields += ", ";
                }
                fields += sq_string(cmd.block[i].text);
            }
            note(cmd.line, "unsupported-command-block", cmd.line.text);
            return "CS.commandBlock(" + sq_string(name) + ", { " + fields + " });";
        }
        note(cmd.line, "unsupported-command", cmd.line.text);
        return "CS.command(" + sq_string(cmd.line.text) + ");";
    }

    void emit_monitor_node(const Block& child) {
        ++m_monitor_count;
        const std::string cond = combine_conditions(child.conditions);
        if (!child.header.empty() && starts_with_ci(child.line.text, "monitor_event")) {
            emit("CS.onEvent(" + sq_string(child.header) + ", function(ctx) {");
        }
        else {
            emit("CS.onConditions(function(ctx) {");
        }
        ++m_indent;
        if (!child.conditions.empty()) {
            emit("if (!(" + cond + ")) { return; }");
        }
        emit_block(child);
        --m_indent;
        emit("});");
    }

    std::string render_monitor(const Block& child) {
        std::ostringstream oss;
        Emitter sub(m_source_name, false, oss, false);
        sub.m_indent = 0;
        sub.emit_monitor_node(child);
        return oss.str();
    }

    static int count_commands(const Block& block) {
        int total = 0;
        for (const Node& node : block.commands) {
            if (node.kind == Node::Kind::Command) ++total;
            else total += count_commands(*node.block);
        }
        return total;
    }

    void collect_factor_monitors(const Block& block, bool inside_monitor, std::vector<const Block*>& out) {
        for (const Node& node : block.commands) {
            if (node.kind != Node::Kind::Block) continue;
            if (node.block->kind == "monitor") {
                if (!inside_monitor) out.push_back(node.block.get());
                collect_factor_monitors(*node.block, true, out);
            }
            else {
                collect_factor_monitors(*node.block, inside_monitor, out);
            }
        }
    }

    void build_factor_plan(const Block& root) {
        std::vector<const Block*> candidates;
        collect_factor_monitors(root, false, candidates);
        std::vector<FactorMonitorCode> entries;
        for (const Block* mon : candidates) {
            FactorMonitorCode entry;
            entry.monitor = mon;
            entry.event = mon->header.empty() ? "monitor_conditions" : mon->header;
            entry.condition_count = static_cast<int>(mon->conditions.size());
            entry.command_count = count_commands(*mon);
            if (parse_generated_monitor(render_monitor(*mon), entry)) {
                entries.push_back(std::move(entry));
            }
        }
        std::map<std::string, std::vector<size_t>> groups;
        std::vector<std::string> order;
        for (size_t i = 0; i < entries.size(); ++i) {
            const std::string key = entries[i].event + "\x1f" + entries[i].skeleton;
            if (groups.find(key) == groups.end()) order.push_back(key);
            groups[key].push_back(i);
        }
        for (const std::string& key : order) {
            std::vector<size_t>& group = groups[key];
            if (group.size() < 2) continue;
            const FactorMonitorCode& first = entries[group[0]];
            const size_t literal_count = first.literals.size();
            if (literal_count == 0) continue;
            std::vector<size_t> varying;
            for (size_t li = 0; li < literal_count; ++li) {
                bool differs = false;
                for (size_t gi = 1; gi < group.size(); ++gi) {
                    if (entries[group[gi]].literals[li].raw != first.literals[li].raw) {
                        differs = true;
                        break;
                    }
                }
                if (differs) varying.push_back(li);
            }
            if (varying.empty() || varying.size() > 8) continue;
            const std::string name = "__s2s_monitor_factory_" + std::to_string(m_factor_helper_count++);
            std::vector<std::string> params;
            for (size_t i = 0; i < varying.size(); ++i) params.push_back("p" + std::to_string(i));
            std::vector<std::string> body_lines = first.lines;
            for (size_t pi = 0; pi < varying.size(); ++pi) {
                const SqLiteral& literal = first.literals[varying[pi]];
                std::string& line = body_lines[static_cast<size_t>(literal.line)];
                line = line.substr(0, static_cast<size_t>(literal.start)) + params[pi] +
                       line.substr(static_cast<size_t>(literal.end));
            }
            std::string header = "function " + name + "(";
            for (size_t i = 0; i < params.size(); ++i) {
                if (i) header += ", ";
                header += params[i];
            }
            header += ") {";
            m_factor_helpers.push_back(header);
            for (const std::string& line : body_lines) {
                m_factor_helpers.push_back("    " + line);
            }
            m_factor_helpers.push_back("}");
            m_factor_helpers.push_back("");
            for (size_t gi = 0; gi < group.size(); ++gi) {
                const FactorMonitorCode& entry = entries[group[gi]];
                std::string args;
                for (size_t pi = 0; pi < varying.size(); ++pi) {
                    if (pi) args += ", ";
                    args += entry.literals[varying[pi]].raw;
                }
                m_factor_plan[entry.monitor] = {name, args};
                m_factor_counts[entry.monitor] = {entry.condition_count, entry.command_count};
                ++m_factor_monitor_count;
            }
        }
        while (!m_factor_helpers.empty() && m_factor_helpers.back().empty()) {
            m_factor_helpers.pop_back();
        }
    }

    void emit_block(const Block& block) {
        for (const Node& node : block.commands) {
            if (m_source_lines) {
                const Line& line = node.kind == Node::Kind::Command ? node.command.line : node.block->line;
                const std::string src = line.file ? basename_of(*line.file) : m_source_name;
                emit("// " + src + ":" + std::to_string(line.number));
            }
            if (node.kind == Node::Kind::Command) {
                emit(command_statement(node.command));
                continue;
            }
            const Block& child = *node.block;
            if (child.kind == "monitor") {
                auto plan = m_factor_plan.find(&child);
                if (m_factor_monitors && plan != m_factor_plan.end()) {
                    ++m_monitor_count;
                    m_condition_count += m_factor_counts[&child].first;
                    m_command_count += m_factor_counts[&child].second;
                    emit(plan->second.first + "(" + plan->second.second + ");");
                }
                else {
                    emit_monitor_node(child);
                }
            }
            else if (child.kind == "while") {
                std::string cond = combine_conditions(child.conditions);
                if (child.negated) {
                    cond = "!(" + cond + ")";
                }
                if (child.holding) {
                    emit("CS.holdingWhile(function() { return " + cond + "; }, function() {");
                    ++m_indent;
                    emit_block(child);
                    --m_indent;
                    emit("});");
                }
                else {
                    emit("while (" + cond + ") {");
                    ++m_indent;
                    emit_block(child);
                    --m_indent;
                    emit("}");
                }
            }
            else if (child.kind == "for") {
                emit_for_each(child);
            }
            else if (child.kind == "if") {
                std::string cond = combine_conditions(child.conditions);
                if (child.negated) {
                    cond = "!(" + cond + ")";
                }
                emit("if (" + cond + ") {");
                ++m_indent;
                emit_block(child);
                --m_indent;
                if (child.else_block) {
                    emit("} else {");
                    ++m_indent;
                    emit_block(*child.else_block);
                    --m_indent;
                }
                emit("}");
            }
            else {
                emit_block(child);
            }
        }
    }

    void emit_for_each(const Block& node) {
        const auto words = tokenize_line(node.for_header);
        if (words.empty()) {
            note(node.line, "unsupported-for-each", node.line.text);
            emit("CS.command(" + sq_string(node.line.text) + ");");
            return;
        }
        const std::string iterator = words[0];
        std::string scope;
        std::string ident;
        if (words.size() > 1) {
            size_t in_idx = words.size();
            for (size_t i = 0; i < words.size(); ++i) {
                if (lower_ascii(words[i]) == "in") {
                    in_idx = i;
                    break;
                }
            }
            if (in_idx == words.size()) {
                note(node.line, "unsupported-for-each", node.line.text);
                emit("CS.command(" + sq_string(node.line.text) + ");");
                return;
            }
            scope = in_idx + 1 < words.size() ? words[in_idx + 1] : "";
            ident = in_idx + 2 < words.size() ? words[in_idx + 2] : "";
        }
        scope = strip_quotes(scope);
        ident = strip_quotes(ident);
        emit("CS.forEach(" + sq_string(iterator) + ", " + sq_string(scope) + ", " + sq_string(ident) +
             ", function(item, ctx) {");
        ++m_indent;
        emit_block(node);
        --m_indent;
        emit("});");
    }

    std::string m_source_name;
    bool m_source_lines = false;
    std::ostream& m_out;
    int m_output_lines = 0;
    bool m_factor_monitors = false;
    std::map<const Block*, std::pair<std::string, std::string>> m_factor_plan; // name, args
    std::map<const Block*, std::pair<int, int>> m_factor_counts; // conditions, commands
    std::vector<std::string> m_factor_helpers;
    int m_factor_helper_count = 0;
    int m_factor_monitor_count = 0;
    std::vector<ReportItem> m_report;
    int m_indent = 0;
    int m_condition_count = 0;
    int m_command_count = 0;
    int m_monitor_count = 0;
};

// ---------------------------------------------------------------------------
// Report / conversion
// ---------------------------------------------------------------------------

struct Report {
    OptimizeStats optimizations;
    bool factor_helpers_enabled = false;
    int factory_helpers = 0;
    int factory_monitors = 0;
    std::string source;
    std::optional<std::string> output;
    int source_lines = 0;
    int output_lines = 0;
    int monitors = 0;
    int conditions = 0;
    int commands = 0;
    std::vector<std::string> included;
    std::vector<ReportItem> unsupported;
};

static std::string report_to_json(const Report& report) {
    std::string out = "{\n";
    out += " \"source\": " + json_string(report.source) + ",\n";
    if (report.output.has_value()) {
        out += " \"output\": " + json_string(*report.output) + ",\n";
    }
    out += " \"source_lines\": " + std::to_string(report.source_lines) + ",\n";
    out += " \"output_lines\": " + std::to_string(report.output_lines) + ",\n";
    out += " \"monitors\": " + std::to_string(report.monitors) + ",\n";
    out += " \"conditions\": " + std::to_string(report.conditions) + ",\n";
    out += " \"commands\": " + std::to_string(report.commands) + ",\n";
    out += " \"optimizations\": {\n";
    out += "  \"dead_statements\": " + std::to_string(report.optimizations.dead_statements) + ",\n";
    out += "  \"empty_monitors\": " + std::to_string(report.optimizations.empty_monitors) + ",\n";
    out += "  \"constant_ifs\": " + std::to_string(report.optimizations.constant_ifs) + ",\n";
    out += "  \"trailing_returns\": " + std::to_string(report.optimizations.trailing_returns) + ",\n";
    out += "  \"unused_counters\": " + std::to_string(report.optimizations.unused_counters) + ",\n";
    out += "  \"merged_monitors\": " + std::to_string(report.optimizations.merged_monitors) + "\n";
    out += " },\n";
    if (report.included.empty()) {
        out += " \"included\": [],\n";
    }
    else {
        out += " \"included\": [\n";
        for (size_t i = 0; i < report.included.size(); ++i) {
            out += "  " + json_string(report.included[i]) + (i + 1 < report.included.size() ? ",\n" : "\n");
        }
        out += " ],\n";
    }
    if (report.unsupported.empty()) {
        out += " \"unsupported\": [],\n";
    }
    else {
        out += " \"unsupported\": [\n";
        for (size_t i = 0; i < report.unsupported.size(); ++i) {
            const ReportItem& item = report.unsupported[i];
            out += "  {\n";
            out += "   \"line\": " + std::to_string(item.line) + ",\n";
            out += "   \"reason\": " + json_string(item.reason) + ",\n";
            out += "   \"text\": " + json_string(item.text) + "\n";
            out += "  }" + std::string(i + 1 < report.unsupported.size() ? ",\n" : "\n");
        }
        out += " ],\n";
    }
    out += " \"unmapped_count\": " + std::to_string(report.unsupported.size());
    if (report.factor_helpers_enabled) {
        out += ",\n \"factored\": {\n";
        out += "  \"helpers\": " + std::to_string(report.factory_helpers) + ",\n";
        out += "  \"monitors\": " + std::to_string(report.factory_monitors) + "\n";
        out += " }";
    }
    out += "\n}";
    return out;
}

static Report build_report(const fs::path& src, const std::optional<fs::path>& dst,
                           const ParsedFile& parsed, const Emitter& emitter, int output_lines) {
    Report report;
    report.source = basename_of(src.string());
    if (dst.has_value()) {
        report.output = basename_of(dst->string());
    }
    report.source_lines = parsed.source_lines;
    report.output_lines = output_lines;
    report.monitors = emitter.monitor_count();
    report.conditions = emitter.condition_count();
    report.commands = emitter.command_count();
    report.included = parsed.included;
    report.unsupported = emitter.report();
    return report;
}

static Report convert(const fs::path& src, const fs::path& dst, const std::optional<fs::path>& report_json,
                      bool source_lines, bool optimize, bool aggressive, bool factor_helpers) {
    ParsedFile parsed = parse_file(src);
    OptimizeStats optimize_stats;
    apply_optimizations(*parsed.root, optimize_stats, aggressive ? 2 : (optimize ? 1 : 0));
    std::ofstream out(dst, std::ios::binary);
    if (!out) {
        throw std::runtime_error("cannot write " + dst.string());
    }
    Emitter emitter(src.string(), source_lines, out, factor_helpers);
    emitter.emit_file(parsed.root);
    out.flush();
    Report report = build_report(src, dst, parsed, emitter, emitter.output_lines());
    report.optimizations = optimize_stats;
    if (factor_helpers) {
        report.factor_helpers_enabled = true;
        report.factory_helpers = emitter.factor_helpers();
        report.factory_monitors = emitter.factor_monitors();
    }
    if (report_json.has_value()) {
        std::ofstream out(*report_json, std::ios::binary);
        if (!out) {
            throw std::runtime_error("cannot write " + report_json->string());
        }
        const std::string json = report_to_json(report);
        out.write(json.data(), static_cast<std::streamsize>(json.size()));
    }
    return report;
}

namespace {
class NullBuffer : public std::streambuf {
protected:
    int overflow(int c) override { return c; }
};
} // namespace

[[maybe_unused]] static Report analyze(const fs::path& src, bool optimize, bool aggressive) {
    ParsedFile parsed = parse_file(src);
    OptimizeStats optimize_stats;
    apply_optimizations(*parsed.root, optimize_stats, aggressive ? 2 : (optimize ? 1 : 0));
    NullBuffer null_buffer;
    std::ostream null_stream(&null_buffer);
    Emitter emitter(src.string(), false, null_stream);
    emitter.emit_file(parsed.root);
    Report report = build_report(src, std::nullopt, parsed, emitter, emitter.output_lines());
    report.optimizations = optimize_stats;
    return report;
}


// ---------------------------------------------------------------------------
// Format profiles, data context, text emitter and profile-driven conversion
// ---------------------------------------------------------------------------

struct ProfileInfo {
    std::string id;
    std::string label;
    std::string family;
    bool parse = false;
    bool emit = false;
    std::unordered_set<std::string> extra_condition_heads;
};

static const std::vector<ProfileInfo>& profile_table() {
    static const std::vector<ProfileInfo> table = [] {
        const std::unordered_set<std::string> rr_heads = {
            "hasresource", "hashiddenresource", "hassettlement", "settlementname",
            "regionname", "isregion", "i_isregion", "factiontype", "factionisalive",
            "i_comparecounter", "i_turnnumber", "randompercent", "i_randompercent", "culture",
            "i_culture", "treasury", "i_treasury", "i_numunits", "i_numbuildings",
            "i_buildingexists", "i_buildingqueued", "i_unitcount", "i_characterlocal",
            "i_agent", "i_inbattle", "i_wonbattle", "i_capture", "i_ismarried",
            "i_femalerecord", "i_loyalty", "i_senate", "i_leader", "i_settlementowner",
            "i_settlementlevel", "i_region", "i_eventcounter", "i_hasancillary", "i_hasoffice",
            "i_isally", "i_war", "diplomacy", "i_army", "i_navy", "militaryservice", "career",
            "trait", "attribute", "isalive",};
        const std::unordered_set<std::string> m2tw_heads = {
            "hasresource", "hashiddenresource", "hassettlement", "settlementname",
            "regionname", "isregion", "i_isregion", "randompercent", "i_randompercent",
            "culture", "i_culture", "treasury", "i_treasury"};
        const std::unordered_set<std::string> rex_heads = {
            "hasresource", "hashiddenresource", "hassettlement", "settlementname",
            "regionname", "isregion", "i_isregion",};
        return std::vector<ProfileInfo>{
            {"rtw-text", "Original Rome: Total War campaign text", "text-script", true, true, {}},
            {"rtw-bi-text", "Rome: Total War Barbarian Invasion campaign text", "text-script", false, false, {}},
            {"rtw-alex-text", "Rome: Total War Alexander campaign text", "text-script", false, false, {}},
            {"rex-text", "REX campaign text", "text-script", true, true, rex_heads},
            {"rex-squirrel", "REX Squirrel module", "squirrel", false, true, {}},
            {"m2ex-squirrel", "M2EX Squirrel module", "squirrel", false, true, {}},
            {"lua", "Lua script (CS compatibility shim)", "lua", false, true, {}},
            {"m2tw-text", "Medieval II: Total War campaign text", "text-script", true, true, m2tw_heads},
            {"rr-text", "Rome Remastered campaign text", "text-script", true, true, rr_heads},
        };
    }();
    return table;
}

static const ProfileInfo* find_profile(const std::string& id) {
    for (const ProfileInfo& profile : profile_table()) {
        if (profile.id == id) {
            return &profile;
        }
    }
    return nullptr;
}

static std::unordered_set<std::string> profile_condition_heads(const ProfileInfo& profile) {
    std::unordered_set<std::string> heads = CONDITION_HEADS;
    for (const std::string& head : profile.extra_condition_heads) {
        heads.insert(lower_ascii(head));
    }
    return heads;
}

static std::string list_profiles_text() {
    std::string out = "id\tlabel\tparse\temit\n";
    for (const ProfileInfo& profile : profile_table()) {
        out += profile.id + "\t" + profile.label + "\t" +
               (profile.parse ? "true" : "false") + "\t" +
               (profile.emit ? "true" : "false") + "\n";
    }
    return out;
}

struct DataContext {
    std::unordered_set<std::string> hidden_resources;
    std::vector<std::string> sources;
};

static std::string read_text_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path.string());
    }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return data;
}

static std::string erase_bom(std::string text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    return text;
}

static std::string strip_semicolon_comments(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    char quote = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            out.push_back(c);
            if (c == '\\' && i + 1 < text.size()) {
                out.push_back(text[++i]);
            }
            else if (c == quote) {
                quote = 0;
            }
        }
        else if (c == '"' || c == '\'') {
            quote = c;
            out.push_back(c);
        }
        else if (c == ';') {
            while (i + 1 < text.size() && text[i + 1] != '\n') {
                ++i;
            }
            if (i + 1 < text.size()) {
                out.push_back('\n');
            }
        }
        else {
            out.push_back(c);
        }
    }
    return out;
}

static std::size_t matching_brace(std::string_view text, std::size_t open) {
    int depth = 0;
    char quote = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == '\\') {
                ++i;
            }
            else if (c == quote) {
                quote = 0;
            }
        }
        else if (c == '"' || c == '\'') {
            quote = c;
        }
        else if (c == '{') {
            ++depth;
        }
        else if (c == '}') {
            if (--depth == 0) {
                return i;
            }
        }
    }
    return std::string::npos;
}

static std::unordered_set<std::string> read_edb_hidden(const fs::path& path) {
    std::unordered_set<std::string> hidden;
    std::istringstream in(erase_bom(read_text_file(path)));
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t semi = line.find(';');
        if (semi != std::string::npos) {
            line.erase(semi);
        }
        const auto words = split_words(line);
        if (words.empty() || lower_ascii(words[0]) != "hidden_resources") {
            continue;
        }
        for (std::size_t i = 1; i < words.size(); ++i) {
            std::string name = words[i];
            while (!name.empty() && (name.back() == ',' || name.back() == ';')) {
                name.pop_back();
            }
            if (!name.empty()) {
                hidden.insert(lower_ascii(name));
            }
        }
    }
    return hidden;
}

static std::unordered_set<std::string> read_sm_resources_hidden(const fs::path& path) {
    std::unordered_set<std::string> hidden;
    const std::string text = strip_semicolon_comments(erase_bom(read_text_file(path)));
    static const std::regex key_re("\"([A-Za-z0-9_.-]+)\"\\s*:\\s*\\{");
    static const std::regex hidden_re("\"subtype\"\\s*:\\s*\"hidden\"", std::regex::icase);
    for (std::sregex_iterator it(text.begin(), text.end(), key_re), end; it != end; ++it) {
        const std::size_t open = static_cast<std::size_t>(it->position() + it->length() - 1);
        const std::size_t close = matching_brace(text, open);
        if (close == std::string::npos) {
            continue;
        }
        const std::string body = text.substr(open, close - open + 1);
        if (std::regex_search(body, hidden_re)) {
            hidden.insert(lower_ascii((*it)[1].str()));
        }
    }
    return hidden;
}

static DataContext load_data_context(const std::optional<fs::path>& edb,
                                     const std::optional<fs::path>& resources,
                                     const std::optional<fs::path>& data_dir) {
    DataContext context;
    std::optional<fs::path> edb_path = edb;
    std::optional<fs::path> resource_path = resources;
    if (data_dir.has_value()) {
        if (!edb_path.has_value()) {
            const fs::path candidate = *data_dir / "export_descr_buildings.txt";
            if (fs::is_regular_file(candidate)) {
                edb_path = candidate;
            }
        }
        if (!resource_path.has_value()) {
            const fs::path candidate = *data_dir / "descr_sm_resources.txt";
            if (fs::is_regular_file(candidate)) {
                resource_path = candidate;
            }
        }
    }
    if (edb_path.has_value()) {
        auto values = read_edb_hidden(*edb_path);
        if (!values.empty()) {
            context.hidden_resources.insert(values.begin(), values.end());
            context.sources.push_back("edb:" + edb_path->string());
        }
    }
    if (resource_path.has_value()) {
        auto values = read_sm_resources_hidden(*resource_path);
        if (!values.empty()) {
            context.hidden_resources.insert(values.begin(), values.end());
            context.sources.push_back("sm_resources:" + resource_path->string());
        }
    }
    return context;
}

struct TransformStats {
    int hidden_mapped = 0;
    int hidden_reversed = 0;
    std::vector<std::string> lossy;
};

static std::string rewrite_condition_text(const std::string& text, const std::string& source,
                                          const std::string& target,
                                          const std::unordered_set<std::string>& hidden,
                                          TransformStats& stats) {
    std::string out = text;
    if (source == "rr-text" && (target == "rex-text" || target == "rex-squirrel" ||
                                    target == "m2ex-squirrel" || target == "lua")) {
        static const std::regex re(R"((^|[\s(])HasResource([ \t]+)([A-Za-z0-9_.-]+))",
                                   std::regex::icase);
        std::string mapped;
        std::size_t last = 0;
        for (std::sregex_iterator it(out.begin(), out.end(), re), end; it != end; ++it) {
            const std::smatch& m = *it;
            const std::size_t pos = static_cast<std::size_t>(m.position());
            mapped.append(out, last, pos - last);
            const std::string name = lower_ascii(m[3].str());
            if (hidden.count(name) != 0) {
                mapped += m[1].str();
                mapped += "HasHiddenResource";
                mapped += m[2].str();
                mapped += m[3].str();
                ++stats.hidden_mapped;
            }
            else {
                mapped += m[0].str();
            }
            last = pos + static_cast<std::size_t>(m.length());
        }
        mapped.append(out, last, std::string::npos);
        out = std::move(mapped);
    }
    else if ((source == "rex-text" || source == "rex-squirrel") && target == "rr-text") {
        static const std::regex re(R"(\bHasHiddenResource\b)", std::regex::icase);
        std::string mapped;
        std::size_t last = 0;
        for (std::sregex_iterator it(out.begin(), out.end(), re), end; it != end; ++it) {
            const std::smatch& m = *it;
            const std::size_t pos = static_cast<std::size_t>(m.position());
            mapped.append(out, last, pos - last);
            mapped += "HasResource";
            ++stats.hidden_reversed;
            last = pos + static_cast<std::size_t>(m.length());
        }
        mapped.append(out, last, std::string::npos);
        out = std::move(mapped);
    }
    return out;
}

static void transform_conditions(Block& block, const std::string& source, const std::string& target,
                                 const std::unordered_set<std::string>& hidden, TransformStats& stats) {
    for (Condition& condition : block.conditions) {
        condition.text = rewrite_condition_text(condition.text, source, target, hidden, stats);
    }
    if ((block.kind == "if" || block.kind == "while" || block.kind == "for") &&
        !block.header.empty()) {
        block.header = rewrite_condition_text(block.header, source, target, hidden, stats);
    }
    for (Node& node : block.commands) {
        if (node.kind == Node::Kind::Block && node.block) {
            transform_conditions(*node.block, source, target, hidden, stats);
        }
    }
    if (block.else_block) {
        transform_conditions(*block.else_block, source, target, hidden, stats);
    }
}

static void append_text_line(std::string& out, int indent, const std::string& text) {
    out.append(static_cast<std::size_t>(indent) * 4, ' ');
    out += trim(text);
    out += '\n';
}

static void emit_text_node(const Node& node, int indent, std::string& out);

static void emit_text_block(const std::shared_ptr<Block>& block, int indent, std::string& out) {
    std::string opener;
    if (block->kind == "monitor") {
        opener = block->header.empty() ? "monitor_conditions" : "monitor_event " + block->header;
    }
    else if (block->kind == "if") {
        opener = (block->negated ? "if_not " : "if ") + block->header;
    }
    else if (block->kind == "while") {
        if (block->holding) {
            opener = "holding_while " + block->header;
        }
        else {
            opener = (block->negated ? "while_not " : "while ") + block->header;
        }
    }
    else if (block->kind == "for") {
        opener = "for_each " + block->for_header;
    }
    else {
        throw std::runtime_error("cannot emit block kind " + block->kind);
    }
    append_text_line(out, indent, opener);
    const bool first_is_header =
        (block->kind == "if" || block->kind == "while" || block->kind == "for") &&
        !block->header.empty();
    for (std::size_t i = 0; i < block->conditions.size(); ++i) {
        if (first_is_header && i == 0 && trim(block->conditions[i].text) == trim(block->header)) {
            continue;
        }
        append_text_line(out, indent + 1, block->conditions[i].text);
    }
    for (const Node& child : block->commands) {
        emit_text_node(child, indent + 1, out);
    }
    if (block->kind == "if" && block->else_block) {
        append_text_line(out, indent, "else");
        for (const Node& child : block->else_block->commands) {
            emit_text_node(child, indent + 1, out);
        }
    }
    const std::string end = block->kind == "monitor" ? "end_monitor"
                            : block->kind == "if" ? "end_if"
                            : block->kind == "while" ? "end_while"
                            : "end_for";
    append_text_line(out, indent, end);
}

static void emit_text_node(const Node& node, int indent, std::string& out) {
    if (node.kind == Node::Kind::Command) {
        append_text_line(out, indent, node.command.line.text);
        if (!node.command.block.empty()) {
            append_text_line(out, indent, "{");
            for (const Line& line : node.command.block) {
                append_text_line(out, indent + 1, line.text);
            }
            append_text_line(out, indent, "}");
        }
        return;
    }
    emit_text_block(node.block, indent, out);
}

static std::string emit_text(const std::shared_ptr<Block>& root) {
    std::string out;
    const bool has_wrapper =
        root->line.number != 0 && lower_ascii(trim(root->line.text)) == "script";
    if (has_wrapper) {
        out += "script\n";
    }
    for (const Node& node : root->commands) {
        emit_text_node(node, 0, out);
    }
    if (has_wrapper) {
        out += "end_script\n";
    }
    return out;
}

static void count_text_block(const std::shared_ptr<Block>& block, int& monitors, int& conditions,
                             int& commands) {
    conditions += static_cast<int>(block->conditions.size());
    for (const Node& node : block->commands) {
        if (node.kind == Node::Kind::Block && node.block) {
            if (node.block->kind == "monitor") {
                ++monitors;
            }
            count_text_block(node.block, monitors, conditions, commands);
        }
        else {
            ++commands;
        }
    }
}


struct LuaEmitResult {
    std::string text;
    int monitors = 0;
    int conditions = 0;
    int commands = 0;
    std::vector<std::string> unsupported;
};

struct LuaConditionParts {
    std::string expr;
    bool use_or = false;
};

static std::string lua_condition_expr(const Condition& condition, int& condition_count) {
    std::string text = trim(condition.text);
    bool neg = false;
    auto lower_prefix = [&](std::string_view prefix) {
        if (text.size() >= prefix.size() &&
            lower_ascii(std::string_view(text).substr(0, prefix.size())) == prefix) {
            text = trim(std::string_view(text).substr(prefix.size()));
            return true;
        }
        return false;
    };
    while (lower_prefix("not ")) {
        neg = !neg;
    }
    std::string expr = "CS.condition(ctx, " + sq_string(text) + ")";
    if (neg) {
        expr = "not (" + expr + ")";
    }
    ++condition_count;
    return expr;
}

static std::string lua_combined_conditions(const std::vector<Condition>& conditions,
                                           int& condition_count) {
    if (conditions.empty()) {
        return "true";
    }
    std::vector<LuaConditionParts> parts;
    for (const Condition& condition : conditions) {
        std::string text = trim(condition.text);
        bool use_or = false;
        if (starts_with_ci(text, "and ")) {
            text = trim(std::string_view(text).substr(4));
        }
        else if (starts_with_ci(text, "or ")) {
            use_or = true;
            text = trim(std::string_view(text).substr(3));
        }
        Condition stripped;
        stripped.line = condition.line;
        stripped.text = text;
        parts.push_back({lua_condition_expr(stripped, condition_count), use_or});
    }
    std::string out = parts[0].expr;
    for (std::size_t i = 1; i < parts.size(); ++i) {
        out += parts[i].use_or ? " or " : " and ";
        out += parts[i].expr;
    }
    return out;
}

static void lua_emit_line(std::string& out, int indent, const std::string& text) {
    out.append(static_cast<std::size_t>(indent) * 4, ' ');
    out += text;
    out += '\n';
}

static void lua_emit_node(const Node& node, int indent, LuaEmitResult& result);

static void lua_emit_block(const std::shared_ptr<Block>& block, int indent, LuaEmitResult& result) {
    if (block->kind == "monitor") {
        ++result.monitors;
        std::string header = "CS.onConditions(function(ctx)";
        if (!block->header.empty()) {
            header = "CS.onEvent(" + sq_string(block->header) + ", function(ctx)";
        }
        lua_emit_line(result.text, indent, header);
        const std::string cond = lua_combined_conditions(block->conditions, result.conditions);
        if (cond != "true") {
            lua_emit_line(result.text, indent + 1, "if not (" + cond + ") then return end");
        }
        for (const Node& child : block->commands) {
            lua_emit_node(child, indent + 1, result);
        }
        lua_emit_line(result.text, indent, "end);");
        return;
    }
    if (block->kind == "if" || block->kind == "while") {
        std::vector<Condition> conditions = block->conditions;
        if (conditions.empty() && !block->header.empty()) {
            conditions.push_back(Condition{block->line, block->header});
        }
        std::string cond = lua_combined_conditions(conditions, result.conditions);
        if (block->negated) {
            cond = "not (" + cond + ")";
        }
        if (block->kind == "if") {
            lua_emit_line(result.text, indent, "if " + cond + " then");
        }
        else {
            lua_emit_line(result.text, indent, "while " + cond + " do");
        }
        for (const Node& child : block->commands) {
            lua_emit_node(child, indent + 1, result);
        }
        if (block->kind == "if" && block->else_block) {
            lua_emit_line(result.text, indent, "else");
            for (const Node& child : block->else_block->commands) {
                lua_emit_node(child, indent + 1, result);
            }
        }
        lua_emit_line(result.text, indent, "end");
        return;
    }
    if (block->kind == "for") {
        result.unsupported.push_back("for_each lowered through CS.forEach: " + block->for_header);
        lua_emit_line(result.text, indent,
                      "CS.forEach(" + sq_string(block->for_header) + ", function(item, ctx)");
        for (const Node& child : block->commands) {
            lua_emit_node(child, indent + 1, result);
        }
        lua_emit_line(result.text, indent, "end);");
        return;
    }
    throw std::runtime_error("cannot emit Lua block kind " + block->kind);
}

static void lua_emit_node(const Node& node, int indent, LuaEmitResult& result) {
    if (node.kind == Node::Kind::Command) {
        ++result.commands;
        const std::string name = lower_ascii(node.command.name);
        const std::string text = node.command.line.text;
        if (name == "terminate_monitor" || name == "return") {
            lua_emit_line(result.text, indent, "return;");
        }
        else if (name == "break") {
            lua_emit_line(result.text, indent, "break;");
        }
        else if (name == "declare_counter") {
            const auto words = split_words(node.command.args);
            if (!words.empty()) {
                lua_emit_line(result.text, indent,
                              "CS.declareCounterPersistent(" + sq_string(words[0]) + ");");
            }
        }
        else {
            if (!node.command.block.empty()) {
                result.unsupported.push_back("braced command block passed through: " + text);
            }
            lua_emit_line(result.text, indent, "CS.command(" + sq_string(text) + ");");
        }
        return;
    }
    lua_emit_block(node.block, indent, result);
}

static LuaEmitResult emit_lua(const std::shared_ptr<Block>& root, const std::string& source_name) {
    LuaEmitResult result;
    lua_emit_line(result.text, 0,
                  "-- Generated by totalwar-script-converter from " + basename_of(source_name));
    lua_emit_line(result.text, 0,
                  "-- Generic Lua target; host API is provided by campaign_script_compat.lua.");
    lua_emit_line(result.text, 0, "local CS = require(\"campaign_script_compat\")");
    result.text += "\n";
    for (const Node& child : root->commands) {
        lua_emit_node(child, 0, result);
    }
    result.text += "\nreturn {}\n";
    return result;
}

struct ProfileConversion {
    std::string source_profile;
    std::string target_profile;
    int source_lines = 0;
    int output_lines = 0;
    int monitors = 0;
    int conditions = 0;
    int commands = 0;
    int hidden_mapped = 0;
    int hidden_reversed = 0;
    std::vector<std::string> included;
    std::vector<std::string> data_sources;
    std::vector<std::string> unsupported;
};

static void write_profile_report(const fs::path& path, const ProfileConversion& conversion) {
    std::string out = "{\n";
    out += " \"source_profile\": " + json_string(conversion.source_profile) + ",\n";
    out += " \"target_profile\": " + json_string(conversion.target_profile) + ",\n";
    out += " \"source_lines\": " + std::to_string(conversion.source_lines) + ",\n";
    out += " \"output_lines\": " + std::to_string(conversion.output_lines) + ",\n";
    out += " \"monitors\": " + std::to_string(conversion.monitors) + ",\n";
    out += " \"conditions\": " + std::to_string(conversion.conditions) + ",\n";
    out += " \"commands\": " + std::to_string(conversion.commands) + ",\n";
    out += " \"hidden_mapped\": " + std::to_string(conversion.hidden_mapped) + ",\n";
    out += " \"hidden_reversed\": " + std::to_string(conversion.hidden_reversed) + ",\n";
    auto write_string_array = [&](const char* name, const std::vector<std::string>& values) {
        out += " \"" + std::string(name) + "\": [";
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i != 0) {
                out += ", ";
            }
            out += json_string(values[i]);
        }
        out += "],\n";
    };
    write_string_array("included", conversion.included);
    write_string_array("data_sources", conversion.data_sources);
    write_string_array("unsupported", conversion.unsupported);
    out += " \"unmapped_count\": " + std::to_string(conversion.unsupported.size()) + "\n";
    out += "}";
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot write " + path.string());
    }
    file.write(out.data(), static_cast<std::streamsize>(out.size()));
}

static ProfileConversion convert_profile(const fs::path& src, const std::optional<fs::path>& dst,
                                         const std::string& source_id, const std::string& target_id,
                                         const std::optional<fs::path>& report_json,
                                         const std::optional<fs::path>& edb,
                                         const std::optional<fs::path>& resources,
                                         const std::optional<fs::path>& data_dir,
                                         bool write_output = true) {
    const ProfileInfo* source = find_profile(source_id);
    const ProfileInfo* target = find_profile(target_id);
    if (source == nullptr) {
        throw std::runtime_error("unknown source profile: " + source_id);
    }
    if (target == nullptr) {
        throw std::runtime_error("unknown target profile: " + target_id);
    }
    if (!source->parse) {
        throw std::runtime_error("profile '" + source->id + "' has no parser");
    }
    if (!target->emit) {
        throw std::runtime_error("profile '" + target->id + "' has no emitter");
    }
    ParsedFile parsed = parse_file(src, profile_condition_heads(*source));
    const DataContext data = load_data_context(edb, resources, data_dir);
    TransformStats transform;
    transform_conditions(*parsed.root, source->id, target->id, data.hidden_resources, transform);
    if (source->id == "rr-text" &&
        (target->id == "rex-text" || target->id == "rex-squirrel") &&
        data.hidden_resources.empty()) {
        transform.lossy.push_back(
            "no EDB/descr_sm_resources data; hidden-resource conditions were not remapped");
    }

    ProfileConversion conversion;
    conversion.source_profile = source->id;
    conversion.target_profile = target->id;
    conversion.source_lines = parsed.source_lines;
    conversion.included = parsed.included;
    conversion.data_sources = data.sources;
    conversion.hidden_mapped = transform.hidden_mapped;
    conversion.hidden_reversed = transform.hidden_reversed;
    conversion.unsupported = transform.lossy;

    std::string output_text;
    if (target->family == "squirrel") {
        std::ostringstream out;
        Emitter emitter(src.string(), false, out, false);
        emitter.emit_file(parsed.root);
        output_text = out.str();
        conversion.monitors = emitter.monitor_count();
        conversion.conditions = emitter.condition_count();
        conversion.commands = emitter.command_count();
        for (const ReportItem& item : emitter.report()) {
            conversion.unsupported.push_back("line " + std::to_string(item.line) + ": " +
                                             item.reason + ": " + item.text);
        }
    }
    else if (target->family == "lua") {
        const LuaEmitResult lua = emit_lua(parsed.root, src.string());
        output_text = lua.text;
        conversion.monitors = lua.monitors;
        conversion.conditions = lua.conditions;
        conversion.commands = lua.commands;
        conversion.unsupported.insert(conversion.unsupported.end(),
                                      lua.unsupported.begin(), lua.unsupported.end());
    }
    else if (target->family == "text-script") {
        output_text = emit_text(parsed.root);
        count_text_block(parsed.root, conversion.monitors, conversion.conditions,
                         conversion.commands);
        if (!parsed.included.empty()) {
            conversion.unsupported.push_back(
                "include_script files were expanded; includes are not preserved in text output");
        }
    }
    else {
        throw std::runtime_error("unsupported target family: " + target->family);
    }
    conversion.output_lines = static_cast<int>(std::count(output_text.begin(), output_text.end(), '\n'));

    if (write_output && dst.has_value()) {
        std::ofstream out(*dst, std::ios::binary);
        if (!out) {
            throw std::runtime_error("cannot write " + dst->string());
        }
        out.write(output_text.data(), static_cast<std::streamsize>(output_text.size()));
    }
    if (report_json.has_value()) {
        write_profile_report(*report_json, conversion);
    }
    return conversion;
}
