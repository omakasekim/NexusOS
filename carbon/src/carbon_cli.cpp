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
    bool jsonOutput = true;
    bool serverMode = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--file" && i + 1 < argc) {
            filePath = argv[++i];
        } else if (arg == "--run" && i + 1 < argc) {
            functionToRun = argv[++i];
        } else if (arg == "--ast") {
            dumpAST = true;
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
        std::cerr << "Usage: carbon-runner --file <source.carbon> [--run <fn>] [--arg <v>] [--ast] [--server]\n";
        return 1;
    }

    std::ifstream file(filePath);
    if (!file.is_open() && !serverMode) {
        std::cout << "{\"success\":false,\"error\":\"Cannot open file: " << filePath << "\"}\n";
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

        if (!functionToRun.empty()) {
            auto res = interpreter.CallFunction(functionToRun, args);
            std::cout << "{"
                      << "\"success\":" << (res.success ? "true" : "false") << ","
                      << "\"language\":\"Carbon (Google Carbon-Lang Engine)\","
                      << "\"function\":\"" << functionToRun << "\","
                      << "\"result\":" << (res.success ? res.value.ToString() : "\"\"") << ","
                      << "\"elapsed_ns\":" << res.elapsedNs << ","
                      << "\"steps_executed\":" << res.stepsExecuted << ","
                      << "\"error\":\"" << res.error << "\""
                      << "}\n";
            return res.success ? 0 : 2;
        }

        // Default: print summary
        std::cout << "{\"success\":true,\"package\":\"" << (ast.package ? ast.package->name : "none")
                  << "\",\"functions_count\":" << ast.functions.size() << "}\n";

    } catch (const std::exception& e) {
        std::cout << "{\"success\":false,\"error\":\"" << e.what() << "\"}\n";
        return 1;
    }

    return 0;
}
