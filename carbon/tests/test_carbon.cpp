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

static std::string readFile(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static bool failsWith(const ExecutionResult& r, const std::string& part) {
    if (!r.success && r.error.find(part) != std::string::npos) return true;
    std::cerr << "  expected error containing '" << part << "', got "
              << (r.success ? "success " + r.value.ToString() : r.error) << "\n";
    return false;
}

static bool isInt(const ExecutionResult& r, int64_t want) {
    if (r.success && r.value.type == CarbonValue::Type::INT && r.value.iVal == want) return true;
    std::cerr << "  expected " << want << ", got " << (r.success ? r.value.ToString() : r.error) << "\n";
    return false;
}

static bool isBool(const ExecutionResult& r, bool want) {
    return r.success && r.value.type == CarbonValue::Type::BOOL && r.value.bVal == want;
}

static void testMixedWidthsAndNarrowTypes() {
    // i32 + i64 is computed in 64 bits; it used to wrap to 32.
    CHECK(isInt(runSource("fn F() -> i64 { var a: i32 = 1; var b: i64 = 5000000000; return a + b; }", "F"), 5000000001LL));
    CHECK(isInt(runSource("fn F() -> i64 { var a: i32 = 1; var b: i64 = 5000000000; return b + a; }", "F"), 5000000001LL));
    // A shift has the type of its left operand.
    CHECK(isInt(runSource("fn F() -> i64 { var a: i64 = 1; var n: i32 = 40; return a << n; }", "F"), 1LL << 40));
    CHECK(isInt(runSource("fn F() -> i32 { return (300 as u8) as i32; }", "F"), 44));
    CHECK(isInt(runSource("fn F() -> i32 { return (200 as i8) as i32; }", "F"), -56));
    CHECK(isInt(runSource("fn F() -> i32 { return (70000 as u16) as i32; }", "F"), 4464));
    CHECK(isInt(runSource("fn F() -> i32 { return (40000 as i16) as i32; }", "F"), -25536));
    CHECK(isInt(runSource("fn F() -> u8 { var a: u8 = 255; a += 1; return a; }", "F"), 0));
    // A negative operand becomes unsigned at the width of the operation before it is divided.
    CHECK(isInt(runSource("fn F() -> u32 { let a: i32 = -1; let b: u32 = 2; return a / b; }", "F"), 2147483647));
    CHECK(isInt(runSource("fn F() -> u32 { let a: i32 = -1; let b: u32 = 7; return a % b; }", "F"), 3));
    CHECK(isInt(runSource("fn F() -> u16 { let a: u16 = 65535; let b: i8 = -1; return a / b; }", "F"), 1));
    CHECK(failsWith(runSource("fn F() -> u8 { let a: u8 = 9; return a / -256; }", "F"), "Division by zero"));
    // f32 storage rounds to single precision.
    auto r = runSource("fn F() -> f64 { var x: f32 = 0.1; return x as f64; }", "F");
    CHECK(r.success && r.value.fVal == static_cast<double>(0.1f));
    // The whole u64 range can be written down and compared with negatives.
    r = runSource("fn F() -> u64 { return 18446744073709551615; }", "F");
    CHECK(r.success && r.value.ToString() == "18446744073709551615");
    CHECK(isBool(runSource("fn F() -> bool { var a: u64 = 1; return a > -1; }", "F"), true));
    CHECK(failsWith(runSource("fn F() -> u64 { return 18446744073709551616; }", "F"), "too large"));
    // An assignment converts to the declared type of the variable.
    CHECK(isInt(runSource("fn F() -> i32 { var a: i32 = 1; a = 2.75; return a; }", "F"), 2));
}

static void testUnaryOperatorsAndLiterals() {
    CHECK(isInt(runSource("fn F() -> i32 { return -1; }", "F"), -1));
    CHECK(isInt(runSource("fn F() -> i64 { return -9223372036854775808; }", "F"), INT64_MIN));
    CHECK(isInt(runSource("fn F(a: i32) -> i32 { return 3 - -a * 2; }", "F", {CarbonValue::FromInt(5)}), 13));
    CHECK(isInt(runSource("fn F() -> i32 { var a: i32 = -2147483647 - 1; return -a; }", "F"), INT32_MIN));
    CHECK(isBool(runSource("fn F() -> bool { return !(1 == 2); }", "F"), true));
    CHECK(isBool(runSource("fn F() -> bool { return not false and (false or true); }", "F"), true));
    CHECK(isInt(runSource("fn F() -> i32 { return 0xFF + 0b101 + 1_000; }", "F"), 1260));
    CHECK(isInt(runSource("fn F() -> i32 { return ('=' as i32) + '\\n'; }", "F"), 71));
    auto r = runSource("fn F() -> f64 { return 1.5e3; }", "F");
    CHECK(r.success && r.value.fVal == 1500.0);
    r = runSource("fn F() -> String { return \"a\\n\\\"b\"; }", "F");
    CHECK(r.success && r.value.sVal == "a\n\"b");
    std::string err;
    CHECK(!parses("fn F() -> i32 { return " + std::string(100000, '-') + "1; }", &err) &&
          err.find("depth") != std::string::npos);
}

static void testScopesAndBindings() {
    CHECK(isInt(runSource("fn F() -> i32 { var x: i32 = 1; if (true) { var x: i32 = 2; } return x; }", "F"), 1));
    CHECK(isInt(runSource("fn F() -> i32 { var x: i32 = 1; if (true) { x = 2; } return x; }", "F"), 2));
    CHECK(failsWith(runSource("fn F() -> i32 { if (true) { var y: i32 = 2; } return y; }", "F"), "Undefined variable 'y'"));
    CHECK(failsWith(runSource("fn F() -> i32 { nosuch = 2; return nosuch; }", "F"), "Undefined variable 'nosuch'"));
    CHECK(failsWith(runSource("fn F() -> i32 { let x: i32 = 1; x = 2; return x; }", "F"), "Cannot assign to 'x'"));
    CHECK(failsWith(runSource("fn F() -> i32 { let x: i32 = 1; x += 2; return x; }", "F"), "Cannot assign to 'x'"));
    CHECK(failsWith(runSource("fn F() -> i32 { var x: i32 = 1; var x: i32 = 2; return x; }", "F"), "already declared"));
    CHECK(failsWith(runSource("fn F() -> i32 { var x: i32; return x + 1; }", "F"), "before it has a value"));
    CHECK(isInt(runSource("fn F() -> i32 { var x: i32; x = 4; return x; }", "F"), 4));
    // The loop body is a fresh scope in every iteration.
    CHECK(isInt(runSource("fn F() -> i32 { var i: i32 = 0; var s: i32 = 0; while (i < 3) { var k: i32 = i; s += k; i += 1; } return s; }", "F"), 3));
}

static void testTypeErrors() {
    CHECK(isBool(runSource("fn F() -> bool { return \"a\" == \"b\"; }", "F"), false));
    CHECK(isBool(runSource("fn F() -> bool { return \"a\" == \"a\"; }", "F"), true));
    CHECK(failsWith(runSource("fn F() -> i32 { return \"a\" + 1; }", "F"), "numeric operands"));
    CHECK(failsWith(runSource("fn F() -> i32 { return true + 1; }", "F"), "numeric operands"));
    CHECK(failsWith(runSource("fn F() -> i32 { return \"7\"; }", "F"), "Cannot convert"));
    CHECK(failsWith(runSource("fn F() -> i32 { var p: Point = 1; return p; }", "F"), "Unsupported type 'Point'"));
    CHECK(failsWith(runSource("fn F() -> i32 { var a: i32 = 1; }", "F"), "without returning a value"));
    CHECK(failsWith(runSource("fn G(a: i32) -> i32 { return a; } fn F() -> i32 { return G(); }", "F"), "expects 1 argument"));
    CHECK(failsWith(runSource("fn G(a: i32) -> i32 { return a; } fn F() -> i32 { return G(1, 2); }", "F"), "expects 1 argument"));
    CHECK(failsWith(runSource("fn F() -> f64 { return Cpp.Cpp_VectorNorm4D(1.0); }", "F"), "expects 4 argument"));
    CHECK(failsWith(runSource("fn F() -> i32 { return 1; } fn F() -> i32 { return 2; }", "F"), "defined twice"));
}

static void testParserReportsWhatItCannotRead() {
    std::string err;
    CHECK(!parses("banana; fn F() -> i32 { return 1; }", &err));
    CHECK(!parses("fn F() -> i32 { return 1; } /* open", &err));
    CHECK(!parses("fn F() -> String { return \"open; }", &err));
    CHECK(!parses("fn F() -> i32 { return 1 @ 2; }", &err));
    CHECK(!parses("fn F() -> i32 { return 12abc; }", &err));
    CHECK(!parses("fn F() -> i32 { return \xEA\xB0\x80; }", &err));
    const std::string elseIf = "fn F(a: i32) -> i32 { if (a > 1) { return 1; } else if (a > 0) { return 2; } else { return 3; } }";
    CHECK(isInt(runSource(elseIf, "F", {CarbonValue::FromInt(2)}), 1));
    CHECK(isInt(runSource(elseIf, "F", {CarbonValue::FromInt(1)}), 2));
    CHECK(isInt(runSource(elseIf, "F", {CarbonValue::FromInt(0)}), 3));
    std::string chain = "fn F(a: i32) -> i32 { if (a == 0) { return 0; }";
    for (int i = 0; i < 20000; ++i) chain += " else if (a == 1) { return 1; }";
    chain += " return 2; }";
    CHECK(!parses(chain, &err) && err.find("depth") != std::string::npos);
}

static void testShortestNumberText() {
    CHECK(CarbonFloatText(0.1) == "0.1");
    CHECK(CarbonFloatText(1e-9) == "1e-09");
    CHECK(CarbonFloatText(1.0 / 3.0) == "0.3333333333333333");
    CHECK(CarbonFloatText(2.0) == "2");
}

// Every bundled driver kernel runs against the simulated hardware bridge.
static void testDriverKernels() {
    const std::string dir = "../os-carbon-drivers/kernels/";
    const std::string uart = readFile(dir + "serial_uart.carbon");
    CHECK(isInt(runSource(uart, "InitSerialPort", {CarbonValue::FromInt(1016), CarbonValue::FromInt(1)}), 1));
    CHECK(Carbon_Inb(1016 + 3) == 3);
    CHECK(isInt(runSource(uart, "DriverSelfTest", {CarbonValue::FromInt(1016)}), 1));
    CHECK(Carbon_Inb(0x1234) == 0xFF);  // nothing answers on an unused port

    const std::string timer = readFile(dir + "hardware_timer.carbon");
    CHECK(isInt(runSource(timer, "CalibrateTimerFrequency", {CarbonValue::FromInt(100)}), 11931));
    CHECK(Carbon_Inb(0x43) == 54 && Carbon_Inb(0x40) == (11931 >> 8));
    CHECK(isInt(runSource(timer, "CalibrateTimerFrequency", {CarbonValue::FromInt(1)}), 0));
    auto r = runSource(timer, "BenchmarkTimerJitter", {CarbonValue::FromInt(100)});
    CHECK(r.success && r.value.fVal >= 0.0);

    const std::string vga = readFile(dir + "vga_framebuffer.carbon");
    CHECK(isInt(runSource(vga, "InitDisplay", {CarbonValue::FromInt(7)}), 0));
    CHECK(g_VgaBuffer[0] == 0x0720 && g_VgaBuffer[1999] == 0x0720);
    CHECK(isInt(runSource(vga, "DrawStatusLine", {CarbonValue::FromInt(80), CarbonValue::FromInt(31)}), 80));
    CHECK(g_VgaBuffer[79] == ((31 << 8) | '=') && g_VgaBuffer[80] == 0x0720);
    CHECK(isInt(runSource(vga, "ProbeDevice", {CarbonValue::FromInt(0x3D4)}), 0));

    const std::string blk = readFile(dir + "block_device.carbon");
    CHECK(isInt(runSource(blk, "ValidateSector", {CarbonValue::FromInt(-1), CarbonValue::FromInt(8)}), 0));
    CHECK(isInt(runSource(blk, "ValidateSector", {CarbonValue::FromInt(7), CarbonValue::FromInt(8)}), 1));
    int32_t want = 7;
    for (int32_t i = 0; i < 512; ++i) {
        want = static_cast<int32_t>(static_cast<uint32_t>(want) * 31u + static_cast<uint32_t>(i));
    }
    CHECK(isInt(runSource(blk, "ComputeSectorChecksum", {CarbonValue::FromInt(7), CarbonValue::FromInt(512)}), want));
}

int main() {
    testMixedWidthsAndNarrowTypes();
    testUnaryOperatorsAndLiterals();
    testScopesAndBindings();
    testTypeErrors();
    testParserReportsWhatItCannotRead();
    testShortestNumberText();
    testDriverKernels();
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
