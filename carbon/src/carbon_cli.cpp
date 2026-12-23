#include "carbon_lexer.hpp"
#include "carbon_parser.hpp"
#include "carbon_runtime.hpp"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cerrno>
#include <cstdlib>

// A command-line value: a whole integer or decimal number, true/false, or text.
static CarbonValue parseArgument(const std::string& text) {
    if (text == "true" || text == "false") return CarbonValue::FromBool(text == "true");
    if (!text.empty() && text.find_first_not_of("0123456789+-.eE") == std::string::npos) {
        char* end = nullptr;
        if (text.find_first_of(".eE") == std::string::npos) {
            errno = 0;
            const long long v = std::strtoll(text.c_str(), &end, 10);
            if (*end == '\0' && end != text.c_str() && errno == 0) return CarbonValue::FromInt(v);
            errno = 0;
            const unsigned long long u = std::strtoull(text.c_str(), &end, 10);
            if (*end == '\0' && end != text.c_str() && errno == 0 && text[0] != '-') {
                return CarbonValue::FromIntBits(u, CarbonIntKind::U64);
            }
        } else {
            const double d = std::strtod(text.c_str(), &end);
            if (*end == '\0' && end != text.c_str()) return CarbonValue::FromFloat(d);
        }
    }
    return CarbonValue::FromString(text);
}

static int usageError(const std::string& msg) {
    std::cout << "{\"success\":false,\"error\":\"" << CarbonJsonEscape(msg) << "\"}\n";
    return 1;
}

int main(int argc, char* argv[]) {
    std::string filePath = "";
    std::string functionToRun = "";
    std::vector<CarbonValue> args;
    bool dumpAST = false;
    uint64_t maxSteps = 0;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--file" && i + 1 < argc) {
            filePath = argv[++i];
        } else if (arg == "--run" && i + 1 < argc) {
            functionToRun = argv[++i];
        } else if (arg == "--ast") {
            dumpAST = true;
        } else if (arg == "--max-steps" && i + 1 < argc) {
            const std::string text = argv[++i];
            errno = 0;
            maxSteps = std::strtoull(text.c_str(), nullptr, 10);
            if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos || errno != 0) {
                return usageError("--max-steps expects a non-negative integer");
            }
        } else if (arg == "--arg" && i + 1 < argc) {
            args.push_back(parseArgument(argv[++i]));
        } else {
            return usageError("Unknown option or missing value: " + arg);
        }
    }

    if (filePath.empty()) {
        std::cerr << "Usage: carbon-runner --file <source.carbon> [--run <fn>] [--arg <v>] [--ast] [--max-steps <n>]\n";
        return 1;
    }

    std::error_code ec;
    std::ifstream file(filePath);
    if (!file.is_open() || std::filesystem::is_directory(filePath, ec)) {
        std::cout << "{\"success\":false,\"error\":\"Cannot open file: " << CarbonJsonEscape(filePath) << "\"}\n";
        return 1;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string source = buffer.str();

    try {
        CarbonLexer lexer(source);
        auto tokens = lexer.Tokenize();

        CarbonParser parser(tokens);
        auto ast = parser.Parse();

        if (dumpAST) {
            std::cout << "{\"success\":true,\"ast\":" << ast.ToJSON() << "}\n";
            return 0;
        }

        CarbonInterpreter interpreter(ast);
        interpreter.SetMaxSteps(maxSteps);

        if (!functionToRun.empty()) {
            auto res = interpreter.CallFunction(functionToRun, args);
            std::string resultJson = "\"\"";
            if (res.success) {
                const auto t = res.value.type;
                if (t == CarbonValue::Type::INT || t == CarbonValue::Type::BOOL ||
                    (t == CarbonValue::Type::FLOAT && std::isfinite(res.value.fVal))) {
                    resultJson = res.value.ToString();
                } else {
                    resultJson = "\"" + CarbonJsonEscape(res.value.ToString()) + "\"";
                }
            }
            std::cout << "{"
                      << "\"success\":" << (res.success ? "true" : "false") << ","
                      << "\"language\":\"Carbon (Google Carbon-Lang Engine)\","
                      << "\"function\":\"" << CarbonJsonEscape(functionToRun) << "\","
                      << "\"result\":" << resultJson << ","
                      << "\"elapsed_ns\":" << res.elapsedNs << ","
                      << "\"steps_executed\":" << res.stepsExecuted << ","
                      << "\"error\":\"" << CarbonJsonEscape(res.error) << "\""
                      << "}\n";
            return res.success ? 0 : 2;
        }

        // Default: print summary
        std::cout << "{\"success\":true,\"package\":\"" << CarbonJsonEscape(ast.package ? ast.package->name : "none")
                  << "\",\"functions_count\":" << ast.functions.size() << "}\n";

    } catch (const std::exception& e) {
        std::cout << "{\"success\":false,\"error\":\"" << CarbonJsonEscape(e.what()) << "\"}\n";
        return 1;
    }

    return 0;
}
