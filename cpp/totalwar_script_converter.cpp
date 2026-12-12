// totalwar-script-converter CLI entry point (core lives in totalwar_script_converter_core.hpp).
#include "totalwar_script_converter_core.hpp"

// ---------------------------------------------------------------------------
// CLI
// ---------------------------------------------------------------------------

static void print_usage() {
    std::cout
        << "usage: totalwar-script-converter [-h] [--report REPORT] [--strict] [--check]\n"
           "                        [--source-lines]\n"
           "                        input [output]\n";
}

int main(int argc, char** argv) {
    std::optional<fs::path> input;
    std::optional<fs::path> output;
    std::optional<fs::path> report_path;
    bool strict = false;
    bool check = false;
    bool source_lines = false;
    bool optimize = false;
    bool aggressive = false;
    bool suggest_factoring = false;
    bool check_updates = false;
    bool factor_helpers = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        }
        if (arg == "--strict") {
            strict = true;
            continue;
        }
        if (arg == "--check") {
            check = true;
            continue;
        }
        if (arg == "--source-lines") {
            source_lines = true;
            continue;
        }
        if (arg == "--optimize") {
            optimize = true;
            continue;
        }
        if (arg == "--aggressive") {
            optimize = true;
            aggressive = true;
            continue;
        }
        if (arg == "--suggest-factoring") {
            suggest_factoring = true;
            continue;
        }
        if (arg == "--check-updates") {
            check_updates = true;
            continue;
        }
        if (arg == "--factor-helpers") {
            factor_helpers = true;
            continue;
        }
        if (arg == "--version") {
            std::cout << "totalwar-script-converter " SCRIPT2SQUIRREL_VERSION << "\n";
            return 0;
        }
        if (arg == "--report") {
            if (i + 1 >= argc) {
                std::cerr << "totalwar-script-converter: --report requires a path\n";
                return 1;
            }
            report_path = fs::path(argv[++i]);
            continue;
        }
        if (!input.has_value()) {
            input = fs::path(arg);
        }
        else if (!output.has_value()) {
            output = fs::path(arg);
        }
        else {
            std::cerr << "totalwar-script-converter: unexpected argument: " << arg << "\n";
            return 1;
        }
    }

    if (!input.has_value()) {
        if (check_updates) {
            std::cout << format_update_check(check_for_updates()) << "\n";
            return 0;
        }
        print_usage();
        return 1;
    }
    if (!check && !output.has_value()) {
        std::cerr << "totalwar-script-converter: output path is required unless --check is used\n";
        return 1;
    }

    try {
        Report report;
        if (check) {
            report = analyze(*input, optimize, aggressive);
        }
        else {
            report = convert(*input, *output, report_path, source_lines, optimize, aggressive, factor_helpers);
        }
        std::cout << (check ? "checked " : "converted ") << report.source_lines
                  << " source lines -> " << report.output_lines << " Squirrel lines\n";
        std::cout << "monitors: " << report.monitors << ", conditions: " << report.conditions
                  << ", commands: " << report.commands << ", unmapped: " << report.unsupported.size()
                  << "\n";
        if (optimize || aggressive) {
            std::cout << "optimized: dead statements " << report.optimizations.dead_statements
                      << ", empty monitors " << report.optimizations.empty_monitors
                      << ", constant ifs " << report.optimizations.constant_ifs
                      << ", trailing returns " << report.optimizations.trailing_returns << "\n";
        }
        if (aggressive) {
            std::cout << "aggressive: unused counters " << report.optimizations.unused_counters
                      << ", merged monitors " << report.optimizations.merged_monitors << "\n";
        }
        if (factor_helpers) {
            std::cout << "factored: " << report.factory_helpers << " helper(s), "
                      << report.factory_monitors << " monitor(s) replaced\n";
        }
        if (!report.included.empty()) {
            std::cout << "included: ";
            for (size_t i = 0; i < report.included.size(); ++i) {
                if (i != 0) {
                    std::cout << ", ";
                }
                std::cout << report.included[i];
            }
            std::cout << "\n";
        }
        if (check_updates) {
            std::cout << format_update_check(check_for_updates()) << "\n";
        }
        if (suggest_factoring) {
            try {
                std::cout << format_factoring(suggest_factoring_file(*input)) << "\n";
            }
            catch (const std::exception& exc) {
                std::cerr << "totalwar-script-converter: factoring analysis failed: " << exc.what() << "\n";
                return 1;
            }
        }
        for (const ReportItem& item : report.unsupported) {
            std::cout << "  line " << item.line << ": " << item.reason << ": " << item.text << "\n";
        }
        if (strict && !report.unsupported.empty()) {
            std::cerr << "strict: failing because " << report.unsupported.size()
                      << " item(s) are unmapped\n";
            return 2;
        }
        return 0;
    }
    catch (const std::exception& exc) {
        std::cerr << "totalwar-script-converter: " << exc.what() << "\n";
        return 1;
    }
}
