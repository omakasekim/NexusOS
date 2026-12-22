// Unit tests for the Carbon lexer, parser and interpreter.
// Build and run: make -C carbon test-unit
#include "../src/carbon_lexer.hpp"
#include "../src/carbon_parser.hpp"
#include "../src/carbon_runtime.hpp"

#include <cstdint>
#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <vector>

static int g_failed = 0;
static int g_passed = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) {                                                              \
            ++g_passed;                                                          \
        } else {                                                                 \
            ++g_failed;                                                          \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
        }                                                                        \
    } while (0)

static ExecutionResult runSource(const std::string& src, const std::string& fn,
                                 std::vector<CarbonValue> args = {}) {
    try {
        CarbonLexer lexer(src);
        CarbonParser parser(lexer.Tokenize());
        CarbonInterpreter interp(parser.Parse());
        return interp.CallFunction(fn, args);
    } catch (const std::exception& e) {
        return {false, CarbonValue::Nil(), e.what(), 0, 0};
    }
}

static bool parses(const std::string& src, std::string* err) {
    try {
        CarbonLexer lexer(src);
        CarbonParser parser(lexer.Tokenize());
        (void)parser.Parse();
        return true;
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
}

// Native reference for kernels/crypto_primitives.carbon.
static uint32_t mixBytes(uint32_t h, uint32_t k) {
    uint32_t kMixed = k * 3432918353u;
    uint32_t rot1 = (kMixed << 15) | (kMixed >> 17);
    rot1 = rot1 * 461845907u;
    uint32_t hMixed = h ^ rot1;
    uint32_t rot2 = (hMixed << 13) | (hMixed >> 19);
    return (rot2 * 5u) + 3864292196u;
}

static uint32_t validatePacketBlock(uint32_t seed, int32_t length) {
    uint32_t hash = seed;
    for (int32_t i = 0; i < length; ++i) {
        uint32_t chunk = static_cast<uint32_t>(static_cast<int32_t>(
            static_cast<uint32_t>(i) * 1103515245u + 12345u));
        hash = mixBytes(hash, chunk);
    }
    return hash;
}

static uint32_t runCryptoBenchmark(int32_t blocks) {
    uint32_t acc = 2166136261u;
    for (int32_t b = 0; b < blocks; ++b) {
        acc = mixBytes(acc, validatePacketBlock(acc + static_cast<uint32_t>(b), 16));
    }
    return acc;
}

static void testUnsignedAndSignedWidths() {
    auto r = runSource("fn F() -> u32 { var x: u32 = 4294967295; x = x + 1; return x; }", "F");
    CHECK(r.success && r.value.iVal == 0);

    r = runSource("fn F() -> i32 { var a: i32 = 2147483647; a += 1; return a; }", "F");
    CHECK(r.success && r.value.iVal == -2147483648LL);

    r = runSource("fn F() -> u32 { var a: u32 = 0; a -= 1; return a; }", "F");
    CHECK(r.success && r.value.iVal == 4294967295LL);

    // i64 multiply overflow wraps instead of being undefined behaviour.
    r = runSource("fn F() -> i64 { var a: i64 = 9223372036854775807; return a * 2; }", "F");
    CHECK(r.success && r.value.iVal == -2);

    // Parameters and return values take their declared width.
    r = runSource("fn F(x: u32) -> u32 { return x * 3; }", "F", {CarbonValue::FromInt(2863311531LL)});
    CHECK(r.success && r.value.iVal == 1);  // 2863311531 * 3 = 2^33 + 1
}

static void testCryptoKernelMatchesNativeU32() {
    std::ifstream f("kernels/crypto_primitives.carbon");
    std::stringstream ss;
    ss << f.rdbuf();
    CHECK(!ss.str().empty());
    for (int blocks : {0, 1, 7, 100}) {
        auto r = runSource(ss.str(), "RunCryptoBenchmark", {CarbonValue::FromInt(blocks)});
        CHECK(r.success);
        CHECK(r.value.iVal == static_cast<int64_t>(runCryptoBenchmark(blocks)));
    }
}

static void testRuntimeErrorsInsteadOfCrashes() {
    auto r = runSource("fn F(a: i64) -> i64 { return a % 0; }", "F", {CarbonValue::FromInt(5)});
    CHECK(!r.success && r.error.find("zero") != std::string::npos);

    r = runSource("fn F(a: i64) -> i64 { return a / 0; }", "F", {CarbonValue::FromInt(5)});
    CHECK(!r.success);

    r = runSource("fn F() -> i64 { var m: i64 = 0 - 9223372036854775807 - 1; return m / (0 - 1); }", "F");
    CHECK(r.success && r.value.iVal == INT64_MIN);

    r = runSource("fn F() -> i64 { var m: i64 = 0 - 9223372036854775807 - 1; return m % (0 - 1); }", "F");
    CHECK(r.success && r.value.iVal == 0);

    r = runSource("fn F(n: i64) -> i64 { return 1 << n; }", "F", {CarbonValue::FromInt(64)});
    CHECK(!r.success && r.error.find("shift") != std::string::npos);

    r = runSource("fn F(n: i64) -> i64 { return 1 << n; }", "F", {CarbonValue::FromInt(-1)});
    CHECK(!r.success);

    r = runSource("fn F() -> u32 { var x: u32 = 1; return x << 31; }", "F");
    CHECK(r.success && r.value.iVal == 2147483648LL);

    r = runSource("fn F() -> i64 { var d: f64 = 1e300; return d as i64; }", "F");
    CHECK(!r.success);

    // Unbounded recursion is reported, not a stack overflow.
    r = runSource("fn R(n: i64) -> i64 { return R(n + 1); }", "R", {CarbonValue::FromInt(0)});
    CHECK(!r.success && r.error.find("depth") != std::string::npos);
}

static void testShortCircuitLogic() {
    auto r = runSource("fn Boom() -> bool { return (1 / 0) == 1; }\n"
                       "fn F() -> bool { return false && Boom(); }", "F");
    CHECK(r.success && r.value.type == CarbonValue::Type::BOOL && !r.value.bVal);

    r = runSource("fn Boom() -> bool { return (1 / 0) == 1; }\n"
                  "fn F() -> bool { return true || Boom(); }", "F");
    CHECK(r.success && r.value.bVal);
}

static void testExactIntegerComparison() {
    // 2^53 + 1 and 2^53 are equal as doubles but not as integers.
    auto r = runSource("fn F() -> bool { var a: i64 = 9007199254740993; return a == 9007199254740992; }", "F");
    CHECK(r.success && !r.value.bVal);

    r = runSource("fn F() -> bool { var a: i64 = 9007199254740993; return a > 9007199254740992; }", "F");
    CHECK(r.success && r.value.bVal);
}

static void testHostileSourceDepthLimits() {
    std::string err;
    std::string deepParens = "fn F() -> i64 { return " + std::string(100000, '(') + "1" +
                             std::string(100000, ')') + "; }";
    CHECK(!parses(deepParens, &err) && err.find("depth") != std::string::npos);

    std::string longChain = "fn F() -> i64 { return 1";
    for (int i = 0; i < 200000; ++i) longChain += " + 1";
    longChain += "; }";
    CHECK(!parses(longChain, &err) && err.find("depth") != std::string::npos);

    std::string deepIfs = "fn F() -> i64 { ";
    for (int i = 0; i < 20000; ++i) deepIfs += "if (true) { ";
    deepIfs += "return 1; ";
    for (int i = 0; i < 20000; ++i) deepIfs += "} ";
    deepIfs += "}";
    CHECK(!parses(deepIfs, &err) && err.find("depth") != std::string::npos);

    // Reasonable nesting still works.
    std::string ok = "fn F() -> i64 { return " + std::string(50, '(') + "1" + std::string(50, ')') + "; }";
    auto r = runSource(ok, "F");
    CHECK(r.success && r.value.iVal == 1);
}

static void testStepsCountNestedCalls() {
    auto r = runSource("fn G(x: i64) -> i64 { var y: i64 = x + 1; return y * 2; }\n"
                       "fn F() -> i64 { var s: i64 = 0; var i: i64 = 0;"
                       " while (i < 100) { s += G(i); i += 1; } return s; }", "F");
    CHECK(r.success && r.value.iVal == 10100);
    CHECK(r.stepsExecuted > 1000);  // includes the 100 nested G() bodies
}

static void testStepBudget() {
    CarbonLexer lexer("fn Spin() -> i64 { var i: i64 = 0; while (true) { i += 1; } return i; }");
    CarbonParser parser(lexer.Tokenize());
    CarbonInterpreter interp(parser.Parse());
    interp.SetMaxSteps(100000);
    auto r = interp.CallFunction("Spin", {});
    CHECK(!r.success && r.error.find("step") != std::string::npos);
    CHECK(r.stepsExecuted <= 100001);
}

int main() {
    testUnsignedAndSignedWidths();
    testCryptoKernelMatchesNativeU32();
    testRuntimeErrorsInsteadOfCrashes();
    testShortCircuitLogic();
    testExactIntegerComparison();
    testHostileSourceDepthLimits();
    testStepsCountNestedCalls();
    testStepBudget();
    std::cout << "carbon unit tests: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
