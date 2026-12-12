// edb_hidden_resources - read hidden_resources from export_descr_buildings.txt
// and map Rome Remastered HasResource conditions to REX HasHiddenResource.
//
// Standalone C++23. No dependency on the totalwar-script-converter converter.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <string>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Options {
    fs::path edb;
    fs::path resources;
    fs::path script;
    fs::path output;
    bool list = false;
    bool quiet = false;
};

struct HiddenResources {
    std::vector<std::string> ordered;  // original spelling, first-seen order
    std::unordered_set<std::string> lower;
};

struct RewriteResult {
    std::string text;
    std::size_t replacements = 0;
};

std::string lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return data;
}

void write_file(const fs::path& path, const std::string& data) {
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

std::vector<std::string> split_lines(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t nl = text.find('\n', start);
        if (nl == std::string_view::npos) {
            lines.emplace_back(text.substr(start));
            break;
        }
        std::string line(text.substr(start, nl - start));
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        start = nl + 1;
    }
    return lines;
}

std::vector<std::string> tokens(const std::string& line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::size_t j = i;
        while (j < line.size() && !std::isspace(static_cast<unsigned char>(line[j]))) ++j;
        out.push_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}

void add_hidden(HiddenResources& result, std::string name) {
    while (!name.empty() && (name.back() == ',' || name.back() == ';')) name.pop_back();
    if (name.empty()) return;
    const std::string key = lower_ascii(name);
    if (result.lower.insert(key).second) result.ordered.push_back(name);
}

void merge_hidden(HiddenResources& into, const HiddenResources& from) {
    for (const auto& name : from.ordered) add_hidden(into, name);
}

std::string erase_bom(std::string text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    return text;
}

HiddenResources read_hidden_resources(const fs::path& path) {
    HiddenResources result;
    std::string text = erase_bom(read_file(path));
    for (std::string line : split_lines(text)) {
        // EDB comments start at ';' and run to end of line.
        const auto semi = line.find(';');
        if (semi != std::string::npos) line.erase(semi);
        const auto toks = tokens(line);
        if (toks.empty() || lower_ascii(toks[0]) != "hidden_resources") continue;
        for (std::size_t i = 1; i < toks.size(); ++i) add_hidden(result, toks[i]);
    }
    return result;
}

// Remove ';' comments outside quoted strings, preserving newlines.
std::string strip_semicolon_comments(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    char quote = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            out.push_back(c);
            if (c == '\\' && i + 1 < text.size()) {
                out.push_back(text[++i]);
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            out.push_back(c);
        } else if (c == ';') {
            while (i + 1 < text.size() && text[i + 1] != '\n') ++i;
            if (i + 1 < text.size()) out.push_back('\n');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::size_t matching_brace(const std::string& text, std::size_t open) {
    int depth = 0;
    char quote = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}') {
            if (--depth == 0) return i;
        }
    }
    return std::string::npos;
}

HiddenResources read_hidden_resources_from_sm_resources(const fs::path& path) {
    HiddenResources result;
    const std::string text = strip_semicolon_comments(erase_bom(read_file(path)));
    static const std::regex key_re("\"([A-Za-z0-9_.-]+)\"\\s*:\\s*\\{");
    static const std::regex hidden_re("\"subtype\"\\s*:\\s*\"hidden\"",
                                      std::regex::icase);
    for (std::sregex_iterator it(text.begin(), text.end(), key_re), end; it != end; ++it) {
        const std::size_t open = static_cast<std::size_t>(it->position() + it->length() - 1);
        const std::size_t close = matching_brace(text, open);
        if (close == std::string::npos) continue;
        const std::string body = text.substr(open, close - open + 1);
        if (std::regex_search(body, hidden_re)) add_hidden(result, (*it)[1].str());
    }
    return result;
}

// Returns the position of a ';' or '//' comment outside a quoted string.
std::size_t comment_start(const std::string& line) {
    char quote = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == ';') {
            return i;
        } else if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
            return i;
        }
    }
    return std::string::npos;
}

std::string rewrite_code_segment(const std::string& code, const HiddenResources& hidden,
                                 std::size_t& replacements) {
    // Word-bounded HasResource plus one resource token. Whitespace is preserved.
    static const std::regex re(R"(\bHasResource\b([ \t]+)([A-Za-z0-9_.-]+))",
                               std::regex::icase);
    std::string out;
    std::size_t last = 0;
    for (std::sregex_iterator it(code.begin(), code.end(), re), end; it != end; ++it) {
        const std::smatch& m = *it;
        out.append(code, last, static_cast<std::size_t>(m.position()) - last);
        const std::string name = lower_ascii(m[2].str());
        if (hidden.lower.count(name)) {
            out += "HasHiddenResource";
            out += m[1].str();
            out += m[2].str();
            ++replacements;
        } else {
            out += m[0].str();
        }
        last = static_cast<std::size_t>(m.position() + m.length());
    }
    out.append(code, last, std::string::npos);
    return out;
}

std::string rewrite_code(const std::string& code, const HiddenResources& hidden,
                        std::size_t& replacements) {
    // Do not rewrite the contents of quoted strings.
    std::string out;
    std::size_t segment_start = 0;
    for (std::size_t i = 0; i < code.size();) {
        const char c = code[i];
        if (c != '"' && c != '\'') {
            ++i;
            continue;
        }
        out += rewrite_code_segment(code.substr(segment_start, i - segment_start), hidden,
                                    replacements);
        const char quote = c;
        const std::size_t start = i++;
        while (i < code.size()) {
            if (code[i] == '\\') {
                i += 2;
                continue;
            }
            if (code[i++] == quote) break;
        }
        out.append(code, start, i - start);
        segment_start = i;
    }
    out += rewrite_code_segment(code.substr(segment_start), hidden, replacements);
    return out;
}

RewriteResult rewrite_script(const std::string& text, const HiddenResources& hidden) {
    RewriteResult result;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const bool has_newline = nl != std::string::npos;
        std::string line = has_newline ? text.substr(pos, nl - pos + 1) : text.substr(pos);
        std::string ending;
        if (has_newline) {
            if (!line.empty() && line.back() == '\n') line.pop_back();
            if (!line.empty() && line.back() == '\r') {
                ending = "\r\n";
                line.pop_back();
            } else {
                ending = "\n";
            }
        }
        const std::size_t comment = comment_start(line);
        const std::string code = comment == std::string::npos ? line : line.substr(0, comment);
        const std::string rest = comment == std::string::npos ? "" : line.substr(comment);
        result.text += rewrite_code(code, hidden, result.replacements);
        result.text += rest;
        result.text += ending;
        if (!has_newline) break;
        pos = nl + 1;
    }
    return result;
}

void print_usage(std::ostream& os) {
    os <<
        "edb_hidden_resources - read RR hidden resources and map HasResource conditions\n\n"
        "Usage:\n"
        "  edb_hidden_resources --edb <export_descr_buildings.txt> [--list]\n"
        "  edb_hidden_resources --resources <descr_sm_resources.txt> [--list]\n"
        "  edb_hidden_resources --edb <export_descr_buildings.txt> --resources <descr_sm_resources.txt>\n"
        "                       --script <campaign_script.txt> [--output <file>] [--quiet]\n\n"
        "At least one of --edb or --resources is required. Both are merged.\n\n"
        "Options:\n"
        "  --edb PATH        export_descr_buildings.txt (classic hidden_resources line)\n"
        "  --resources PATH  descr_sm_resources.txt (RR \"subtype\": \"hidden\")\n"
        "  --list            print hidden resources, one per line\n"
        "  --script PATH     campaign script to rewrite\n"
        "  --output PATH     write rewritten script here (default: stdout)\n"
        "  --quiet           suppress the summary on stderr\n"
        "  -h, --help        show this help\n";
}

Options parse_args(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need_value = [&](const char* what) -> std::string {
            if (i + 1 >= argc) throw std::runtime_error(std::string(what) + " requires a value");
            return argv[++i];
        };
        if (arg == "-h" || arg == "--help") {
            print_usage(std::cout);
            std::exit(0);
        } else if (arg == "--edb") {
            opt.edb = need_value("--edb");
        } else if (arg == "--resources") {
            opt.resources = need_value("--resources");
        } else if (arg == "--script") {
            opt.script = need_value("--script");
        } else if (arg == "--output") {
            opt.output = need_value("--output");
        } else if (arg == "--list") {
            opt.list = true;
        } else if (arg == "--quiet") {
            opt.quiet = true;
        } else {
            throw std::runtime_error("unknown option: " + arg);
        }
    }
    if (opt.edb.empty() && opt.resources.empty()) {
        throw std::runtime_error("at least one of --edb or --resources is required");
    }
    return opt;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        Options opt = parse_args(argc, argv);
        HiddenResources hidden;
        if (!opt.edb.empty()) {
            const HiddenResources edb = read_hidden_resources(opt.edb);
            if (edb.ordered.empty()) {
                std::cerr << "warning: no hidden_resources line found in " << opt.edb << "\n";
            }
            merge_hidden(hidden, edb);
        }
        if (!opt.resources.empty()) {
            const HiddenResources res = read_hidden_resources_from_sm_resources(opt.resources);
            if (res.ordered.empty()) {
                std::cerr << "warning: no hidden resources found in " << opt.resources << "\n";
            }
            merge_hidden(hidden, res);
        }

        if (opt.list || opt.script.empty()) {
            for (const auto& name : hidden.ordered) std::cout << name << '\n';
        }

        if (!opt.script.empty()) {
            const std::string text = read_file(opt.script);
            const RewriteResult r = rewrite_script(text, hidden);
            if (!opt.output.empty()) {
                write_file(opt.output, r.text);
            } else {
                std::cout.write(r.text.data(), static_cast<std::streamsize>(r.text.size()));
            }
            if (!opt.quiet) {
                std::cerr << "hidden resources: " << hidden.ordered.size()
                          << "; HasResource rewrites: " << r.replacements << '\n';
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "edb_hidden_resources: " << e.what() << "\n";
        return 2;
    }
}
