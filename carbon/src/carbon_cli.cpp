#include "carbon_lexer.hpp"
#include "carbon_parser.hpp"
#include "carbon_runtime.hpp"
#include <iostream>
#include <fstream>
#include <sstream>

int main(int argc, char* argv[]) {
    std::string filePath = "";
    std::string functionToRun = "";
    std::vector<CarbonValue> args;
    bool dumpAST = false;
    uint64_t maxSteps = 0;
    bool serverMode = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--file" && i + 1 < argc) {
            filePath = argv[++i];
        } else if (arg == "--run" && i + 1 < argc) {
            functionToRun = argv[++i];
        } else if (arg == "--ast") {
            dumpAST = true;
        } else if (arg == "--max-steps" && i + 1 < argc) {
            try {
                maxSteps = std::stoull(argv[++i]);
            } catch (...) {
                std::cout << "{\"success\":false,\"error\":\"--max-steps expects a non-negative integer\"}\n";
                return 1;
            }
        } else if (arg == "--server") {
            serverMode = true;
        } else if (arg == "--arg" && i + 1 < argc) {
            std::string valStr = argv[++i];
            try {
                if (valStr.find('.') != std::string::npos) {
                    args.push_back(CarbonValue::FromFloat(std::stod(valStr)));
                } else {
                    args.push_back(CarbonValue::FromInt(std::stoll(valStr)));
                }
            } catch (...) {
                args.push_back(CarbonValue::FromString(valStr));
            }
        }
    }

    if (filePath.empty() && !serverMode) {
        std::cerr << "Usage: carbon-runner --file <source.carbon> [--run <fn>] [--arg <v>] [--ast] [--max-steps <n>] [--server]\n";
        return 1;
    }

    std::ifstream file(filePath);
    if (!file.is_open() && !serverMode) {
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
