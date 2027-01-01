#ifndef CARBON_RUNTIME_HPP
#define CARBON_RUNTIME_HPP

#include "carbon_parser.hpp"
#include "../include/polyglot_bridge.h"
#include "../../os-carbon-drivers/include/carbon_hardware_bridge.h"
#include <unordered_map>
#include <iostream>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cerrno>
#include <cmath>
#include <cstdint>

// Integer width/signedness carried by INT values. LIT is an integer literal
// without a type: 64-bit signed, adopting the type of the operand it meets.
enum class CarbonIntKind : uint8_t { LIT, I8, I16, I32, I64, U8, U16, U32, U64 };

inline bool CarbonIsSigned(CarbonIntKind k) { return k <= CarbonIntKind::I64; }
inline int CarbonBitWidth(CarbonIntKind k) {
    switch (k) {
        case CarbonIntKind::I8: case CarbonIntKind::U8: return 8;
        case CarbonIntKind::I16: case CarbonIntKind::U16: return 16;
        case CarbonIntKind::I32: case CarbonIntKind::U32: return 32;
        default: return 64;
    }
}

// Shortest decimal text that reads back as exactly the same double.
inline std::string CarbonFloatText(double v) {
    char buf[64];
    for (int precision = 15; precision <= 17; ++precision) {
        snprintf(buf, sizeof(buf), "%.*g", precision, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    return buf;
}

struct CarbonValue {
    enum class Type { NIL, BOOL, INT, FLOAT, STRING };
    Type type = Type::NIL;
    bool bVal = false;
    int64_t iVal = 0;
    double fVal = 0.0;
    std::string sVal = "";
    CarbonIntKind intKind = CarbonIntKind::LIT;

    static CarbonValue FromInt(int64_t v) { CarbonValue cv; cv.type = Type::INT; cv.iVal = v; cv.fVal = static_cast<double>(v); return cv; }
    // Two's-complement wrap of bits into the given width (no signed overflow UB).
    static CarbonValue FromIntBits(uint64_t bits, CarbonIntKind kind) {
        CarbonValue cv;
        cv.type = Type::INT;
        cv.intKind = kind;
        switch (kind) {
            case CarbonIntKind::I8: cv.iVal = static_cast<int8_t>(static_cast<uint8_t>(bits)); break;
            case CarbonIntKind::I16: cv.iVal = static_cast<int16_t>(static_cast<uint16_t>(bits)); break;
            case CarbonIntKind::U8: cv.iVal = static_cast<int64_t>(bits & 0xFFULL); break;
            case CarbonIntKind::U16: cv.iVal = static_cast<int64_t>(bits & 0xFFFFULL); break;
            case CarbonIntKind::I32: cv.iVal = static_cast<int32_t>(static_cast<uint32_t>(bits)); break;
            case CarbonIntKind::U32: cv.iVal = static_cast<int64_t>(bits & 0xFFFFFFFFULL); break;
            default: cv.iVal = static_cast<int64_t>(bits); break;
        }
        cv.fVal = (kind == CarbonIntKind::U64) ? static_cast<double>(static_cast<uint64_t>(cv.iVal))
                                               : static_cast<double>(cv.iVal);
        return cv;
    }
    static CarbonValue FromFloat(double v) {
        CarbonValue cv; cv.type = Type::FLOAT; cv.fVal = v;
        // Out-of-range float -> int conversion is UB; keep iVal at 0 then.
        cv.iVal = (std::isfinite(v) && v >= -9.2e18 && v <= 9.2e18) ? static_cast<int64_t>(v) : 0;
        return cv;
    }
    static CarbonValue FromBool(bool v) { CarbonValue cv; cv.type = Type::BOOL; cv.bVal = v; return cv; }
    static CarbonValue FromString(std::string v) { CarbonValue cv; cv.type = Type::STRING; cv.sVal = std::move(v); return cv; }
    static CarbonValue Nil() { return CarbonValue(); }

    double AsNumber() const {
        if (type == Type::FLOAT) return fVal;
        if (type == Type::INT) {
            return intKind == CarbonIntKind::U64 ? static_cast<double>(static_cast<uint64_t>(iVal))
                                                 : static_cast<double>(iVal);
        }
        if (type == Type::BOOL) return bVal ? 1.0 : 0.0;
        return 0.0;
    }

    bool Truthy() const {
        if (type == Type::BOOL) return bVal;
        if (type == Type::INT) return iVal != 0;
        return AsNumber() != 0.0;
    }

    std::string ToString() const {
        if (type == Type::FLOAT) {
            return CarbonFloatText(fVal);
        }
        if (type == Type::INT) {
            if (intKind == CarbonIntKind::U64) return std::to_string(static_cast<uint64_t>(iVal));
            return std::to_string(iVal);
        }
        if (type == Type::BOOL) return bVal ? "true" : "false";
        if (type == Type::STRING) return sVal;
        return "nil";
    }
};

struct ExecutionResult {
    bool success;
    CarbonValue value;
    std::string error;
    uint64_t elapsedNs;
    uint64_t stepsExecuted;
};

// Types the interpreter knows. Integer entries mirror CarbonIntKind.
enum CarbonTypeId : int { CT_VOID, CT_AUTO, CT_BOOL, CT_STRING, CT_F32, CT_F64, CT_UNSUPPORTED, CT_INT_BASE };

inline int CarbonResolveType(const std::string& t) {
    static const std::unordered_map<std::string, int> table = [] {
        const auto intId = [](CarbonIntKind k) { return CT_INT_BASE + static_cast<int>(k); };
        return std::unordered_map<std::string, int>{
            {"", CT_VOID}, {"void", CT_VOID}, {"auto", CT_AUTO}, {"bool", CT_BOOL}, {"String", CT_STRING},
            {"f32", CT_F32}, {"f64", CT_F64},
            {"i8", intId(CarbonIntKind::I8)}, {"i16", intId(CarbonIntKind::I16)}, {"i32", intId(CarbonIntKind::I32)},
            {"i64", intId(CarbonIntKind::I64)}, {"Int", intId(CarbonIntKind::I64)},
            {"u8", intId(CarbonIntKind::U8)}, {"u16", intId(CarbonIntKind::U16)}, {"u32", intId(CarbonIntKind::U32)},
            {"u64", intId(CarbonIntKind::U64)}, {"UInt", intId(CarbonIntKind::U64)}};
    }();
    const auto it = table.find(t);
    return it == table.end() ? static_cast<int>(CT_UNSUPPORTED) : it->second;
}

// Converts a value to a declared Carbon type (parameter, variable, return
// type or `as` cast); throws when there is no such conversion.
inline CarbonValue CarbonCoerceToType(const CarbonValue& v, int typeId, const std::string& typeName) {
    if (typeId == CT_VOID) return v;
    if (typeId == CT_UNSUPPORTED) throw std::runtime_error("Unsupported type '" + typeName + "'");
    if (v.type == CarbonValue::Type::NIL) throw std::runtime_error("Expected a value of type " + typeName + ", got none");
    const bool isString = v.type == CarbonValue::Type::STRING;
    if (typeId == CT_AUTO) {
        // A bare literal has to settle on a type once it is stored.
        return v.type == CarbonValue::Type::INT && v.intKind == CarbonIntKind::LIT
                   ? CarbonValue::FromIntBits(static_cast<uint64_t>(v.iVal), CarbonIntKind::I64) : v;
    }
    if (isString != (typeId == CT_STRING)) {
        throw std::runtime_error(isString ? "Cannot convert a String to " + typeName : "Cannot convert a number or bool to String");
    }
    if (isString) return v;
    if (typeId == CT_F64) return CarbonValue::FromFloat(v.AsNumber());
    if (typeId == CT_F32) {
        const double d = v.AsNumber();
        // Finite doubles above the f32 range become infinite, as in IEEE 754.
        if (std::isfinite(d) && std::fabs(d) > 3.4028235677973366e38) {
            return CarbonValue::FromFloat(std::copysign(HUGE_VAL, d));
        }
        return CarbonValue::FromFloat(static_cast<double>(static_cast<float>(d)));
    }
    if (typeId == CT_BOOL) return CarbonValue::FromBool(v.Truthy());
    const auto kind = static_cast<CarbonIntKind>(typeId - CT_INT_BASE);
    if (v.type == CarbonValue::Type::INT) return CarbonValue::FromIntBits(static_cast<uint64_t>(v.iVal), kind);
    if (v.type == CarbonValue::Type::BOOL) return CarbonValue::FromIntBits(v.bVal ? 1 : 0, kind);
    const double d = std::trunc(v.fVal);
    const bool unsignedTarget = !CarbonIsSigned(kind);
    if (!std::isfinite(d) || d < (unsignedTarget ? 0.0 : -9223372036854775808.0) ||
        d >= (unsignedTarget ? 18446744073709551616.0 : 9223372036854775808.0)) {
        throw std::runtime_error("Float value out of range for conversion to " + typeName);
    }
    return CarbonValue::FromIntBits(unsignedTarget ? static_cast<uint64_t>(d)
                                                   : static_cast<uint64_t>(static_cast<int64_t>(d)), kind);
}

// One block scope. Names and types point into the AST, which outlives it.
class CarbonEnvironment {
public:
    struct Slot {
        const std::string* name;
        const std::string* typeName;
        int typeId;
        bool isMutable;
        CarbonValue value;
    };

    explicit CarbonEnvironment(CarbonEnvironment* parent = nullptr) : parent_(parent) {}

    void Define(const std::string& name, const std::string& typeName, int typeId, bool isMutable, CarbonValue value) {
        for (const Slot& s : slots_) {
            if (*s.name == name) throw std::runtime_error("Variable '" + name + "' is already declared in this scope");
        }
        slots_.push_back({&name, &typeName, typeId, isMutable, std::move(value)});
    }

    // The innermost variable of that name; throws when there is none.
    // The reference is valid until the next Define.
    Slot& Find(const std::string& name) {
        for (CarbonEnvironment* env = this; env; env = env->parent_) {
            for (Slot& s : env->slots_) {
                if (*s.name == name) return s;
            }
        }
        throw std::runtime_error("Undefined variable '" + name + "'");
    }

    void Clear() { slots_.clear(); }

private:
    std::vector<Slot> slots_;
    CarbonEnvironment* parent_;
};

class CarbonInterpreter {
public:
    static constexpr int kMaxCallDepth = 1000;
    static constexpr int kMaxEvalNesting = 4000;

    explicit CarbonInterpreter(CarbonSourceFile ast)
        : ast_(std::move(ast)) {
        for (const auto& fn : ast_.functions) {
            if (!functions_.emplace(fn->name, fn).second) {
                throw std::runtime_error("Function '" + fn->name + "' is defined twice");
            }
        }
    }

    // 0 = unlimited. When set, execution fails once this many statements and
    // expressions have been evaluated (guards against runaway loops).
    void SetMaxSteps(uint64_t maxSteps) { maxSteps_ = maxSteps; }

    ExecutionResult CallFunction(const std::string& name, const std::vector<CarbonValue>& args) {
        auto it = functions_.find(name);
        if (it == functions_.end()) {
            return {false, CarbonValue::Nil(), "Function '" + name + "' not found in Carbon package", 0, 0};
        }
        stepsExecuted_ = 0;
        callDepth_ = 0;
        evalNesting_ = 0;
        auto start = std::chrono::steady_clock::now();
        try {
            CarbonValue result = invoke(*it->second, args);
            auto end = std::chrono::steady_clock::now();
            uint64_t elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            return {true, result, "", elapsed, stepsExecuted_};
        } catch (const std::exception& e) {
            auto end = std::chrono::steady_clock::now();
            uint64_t elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            return {false, CarbonValue::Nil(), e.what(), elapsed, stepsExecuted_};
        }
    }

private:
    enum Op : int {
        OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_XOR, OP_BAND, OP_LAND, OP_BOR, OP_LOR,
        OP_SHL, OP_SHR, OP_GT, OP_GE, OP_LT, OP_LE, OP_EQ, OP_NE, OP_UNKNOWN
    };

    struct DepthGuard {
        int& depth;
        DepthGuard(int& d, int limit, const char* msg) : depth(d) {
            if (++depth > limit) {
                --depth;
                throw std::runtime_error(msg);
            }
        }
        ~DepthGuard() { --depth; }
    };

    CarbonSourceFile ast_;
    std::unordered_map<std::string, std::shared_ptr<FunctionDecl>> functions_;
    uint64_t stepsExecuted_ = 0;
    uint64_t maxSteps_ = 0;
    int callDepth_ = 0;
    int evalNesting_ = 0;

    void countStep() {
        ++stepsExecuted_;
        if (maxSteps_ != 0 && stepsExecuted_ > maxSteps_) {
            throw std::runtime_error("Execution step limit exceeded (" + std::to_string(maxSteps_) + " steps)");
        }
    }

    static CarbonValue coerce(const CarbonValue& v, const std::string& typeName, int& typeId) {
        if (typeId < 0) typeId = CarbonResolveType(typeName);
        return CarbonCoerceToType(v, typeId, typeName);
    }

    static void checkArgCount(const std::string& name, size_t want, size_t got) {
        if (want == got) return;
        throw std::runtime_error("Function '" + name + "' expects " + std::to_string(want) + " argument" +
                                 (want == 1 ? "" : "s") + ", got " + std::to_string(got));
    }

    CarbonValue invoke(const FunctionDecl& fn, const std::vector<CarbonValue>& args) {
        DepthGuard guard(callDepth_, kMaxCallDepth, "Maximum call depth exceeded (1000 nested calls)");
        checkArgCount(fn.name, fn.params.size(), args.size());
        CarbonEnvironment env;
        for (size_t i = 0; i < args.size(); ++i) {
            const Parameter& p = fn.params[i];
            CarbonValue v = coerce(args[i], p.type, p.typeId);
            env.Define(p.name, p.type, p.typeId, false, std::move(v));
        }
        bool returned = false;
        CarbonValue result = executeBlock(fn.body, env, returned);
        if (fn.returnTypeId < 0) fn.returnTypeId = CarbonResolveType(fn.returnType);
        if (fn.returnTypeId == CT_VOID) return CarbonValue::Nil();
        if (!returned) throw std::runtime_error("Function '" + fn.name + "' ended without returning a value");
        return CarbonCoerceToType(result, fn.returnTypeId, fn.returnType);
    }

    static int resolveOp(const std::string& op) {
        static const std::unordered_map<std::string, int> table = {
            {"+", OP_ADD}, {"-", OP_SUB}, {"*", OP_MUL}, {"/", OP_DIV}, {"%", OP_MOD},
            {"^", OP_XOR}, {"&", OP_BAND}, {"&&", OP_LAND}, {"|", OP_BOR}, {"||", OP_LOR},
            {"<<", OP_SHL}, {">>", OP_SHR}, {">", OP_GT}, {">=", OP_GE}, {"<", OP_LT},
            {"<=", OP_LE}, {"==", OP_EQ}, {"!=", OP_NE}};
        auto it = table.find(op);
        return it == table.end() ? OP_UNKNOWN : it->second;
    }

    // Literals adopt the other operand's type, a wider type wins over a
    // narrower one, and at equal width unsigned wins (as in C++).
    static CarbonIntKind commonKind(CarbonIntKind l, CarbonIntKind r) {
        if (l == r || r == CarbonIntKind::LIT) return l;
        if (l == CarbonIntKind::LIT) return r;
        const int lw = CarbonBitWidth(l), rw = CarbonBitWidth(r);
        if (lw != rw) return lw > rw ? l : r;
        return CarbonIsSigned(l) ? r : l;
    }

    static CarbonValue intArith(int op, const CarbonValue& l, const CarbonValue& r) {
        const CarbonIntKind kind = (op == OP_SHL || op == OP_SHR) ? l.intKind : commonKind(l.intKind, r.intKind);
        const uint64_t a = static_cast<uint64_t>(l.iVal);
        const uint64_t b = static_cast<uint64_t>(r.iVal);
        switch (op) {
            case OP_ADD: return CarbonValue::FromIntBits(a + b, kind);
            case OP_SUB: return CarbonValue::FromIntBits(a - b, kind);
            case OP_MUL: return CarbonValue::FromIntBits(a * b, kind);
            case OP_XOR: return CarbonValue::FromIntBits(a ^ b, kind);
            case OP_BAND: return CarbonValue::FromIntBits(a & b, kind);
            case OP_BOR: return CarbonValue::FromIntBits(a | b, kind);
            case OP_DIV:
            case OP_MOD: {
                // A negative operand of an unsigned operation is converted first: -1 as u32 is 2^32 - 1.
                const auto operand = [kind](const CarbonValue& v) {
                    return v.iVal < 0 && !CarbonIsSigned(kind)
                               ? CarbonValue::FromIntBits(static_cast<uint64_t>(v.iVal), kind).iVal : v.iVal;
                };
                const int64_t x = operand(l), y = operand(r);
                if (y == 0) {
                    throw std::runtime_error(op == OP_DIV ? "Division by zero in Carbon expression"
                                                          : "Modulo by zero in Carbon expression");
                }
                if (CarbonIsSigned(kind)) {
                    if (x == INT64_MIN && y == -1) {
                        return CarbonValue::FromIntBits(op == OP_DIV ? static_cast<uint64_t>(x) : 0, kind);
                    }
                    return CarbonValue::FromIntBits(static_cast<uint64_t>(op == OP_DIV ? x / y : x % y), kind);
                }
                const uint64_t ux = static_cast<uint64_t>(x), uy = static_cast<uint64_t>(y);
                return CarbonValue::FromIntBits(op == OP_DIV ? ux / uy : ux % uy, kind);
            }
            case OP_SHL:
            case OP_SHR: {
                const int width = CarbonBitWidth(kind);
                if (r.iVal < 0 || r.iVal >= width) {  // a huge u64 count is negative here
                    throw std::runtime_error("Invalid shift count " + r.ToString() + " out of range for " +
                                             std::to_string(width) + "-bit integer");
                }
                const unsigned n = static_cast<unsigned>(r.iVal);
                if (op == OP_SHL) return CarbonValue::FromIntBits(a << n, kind);
                if (CarbonIsSigned(kind)) {
                    return CarbonValue::FromIntBits(static_cast<uint64_t>(l.iVal >> n), kind);
                }
                return CarbonValue::FromIntBits(a >> n, kind);
            }
            default: break;
        }
        throw std::runtime_error("Unsupported integer operator");
    }

    static CarbonValue arith(int op, const std::string& opText, const CarbonValue& l, const CarbonValue& r) {
        const bool lInt = l.type == CarbonValue::Type::INT, rInt = r.type == CarbonValue::Type::INT;
        if (lInt && rInt) return intArith(op, l, r);
        if ((!lInt && l.type != CarbonValue::Type::FLOAT) || (!rInt && r.type != CarbonValue::Type::FLOAT)) {
            throw std::runtime_error("Operator '" + opText + "' requires numeric operands");
        }
        const double a = l.AsNumber(), b = r.AsNumber();
        switch (op) {
            case OP_ADD: return CarbonValue::FromFloat(a + b);
            case OP_SUB: return CarbonValue::FromFloat(a - b);
            case OP_MUL: return CarbonValue::FromFloat(a * b);
            case OP_DIV:
                if (b == 0.0) throw std::runtime_error("Division by zero in Carbon expression");
                return CarbonValue::FromFloat(a / b);
            default: throw std::runtime_error("Operator '" + opText + "' requires integer operands");
        }
    }

    static int compareValues(const CarbonValue& l, const CarbonValue& r) {
        if (l.type == CarbonValue::Type::INT && r.type == CarbonValue::Type::INT) {
            const bool lNeg = l.iVal < 0 && l.intKind != CarbonIntKind::U64;
            const bool rNeg = r.iVal < 0 && r.intKind != CarbonIntKind::U64;
            if (lNeg != rNeg) return lNeg ? -1 : 1;
            const uint64_t a = static_cast<uint64_t>(l.iVal), b = static_cast<uint64_t>(r.iVal);
            return a < b ? -1 : (a > b ? 1 : 0);
        }
        if (l.type == CarbonValue::Type::STRING && r.type == CarbonValue::Type::STRING) {
            const int c = l.sVal.compare(r.sVal);
            return c < 0 ? -1 : (c > 0 ? 1 : 0);
        }
        if (l.type == CarbonValue::Type::STRING || r.type == CarbonValue::Type::STRING ||
            l.type == CarbonValue::Type::NIL || r.type == CarbonValue::Type::NIL) {
            throw std::runtime_error("Cannot compare values of these types");
        }
        const double a = l.AsNumber(), b = r.AsNumber();
        if (a < b) return -1;
        if (a > b) return 1;
        if (a == b) return 0;
        return 2;  // unordered (NaN)
    }

    static void requireValue(const CarbonValue& v, const std::string& name) {
        if (v.type == CarbonValue::Type::NIL) {
            throw std::runtime_error("Variable '" + name + "' is used before it has a value");
        }
    }

    // Truth value of a condition or logical operand.
    static bool truth(const CarbonValue& v) {
        if (v.type == CarbonValue::Type::STRING || v.type == CarbonValue::Type::NIL) {
            throw std::runtime_error("A condition must be a bool or a number");
        }
        return v.Truthy();
    }

    bool condition(const std::shared_ptr<CarbonExpr>& expr, CarbonEnvironment& env) {
        return truth(evaluateExpr(expr, env));
    }

    CarbonValue executeBlock(const std::vector<std::shared_ptr<CarbonStmt>>& stmts,
                             CarbonEnvironment& env, bool& returned) {
        for (const auto& s : stmts) {
            CarbonValue r = executeStatement(s, env, returned);
            if (returned) return r;
        }
        return CarbonValue::Nil();
    }

    CarbonValue executeStatement(const std::shared_ptr<CarbonStmt>& stmt,
                                 CarbonEnvironment& env, bool& returned) {
        countStep();
        DepthGuard nest(evalNesting_, kMaxEvalNesting, "Maximum evaluation nesting depth exceeded");
        switch (stmt->GetType()) {
            case ASTNodeType::VARIABLE_DECL: {
                auto* decl = static_cast<VariableDeclStmt*>(stmt.get());
                if (decl->typeId < 0) decl->typeId = CarbonResolveType(decl->typeAnnotation);
                CarbonValue value;  // NIL until the first assignment
                if (decl->init) {
                    value = CarbonCoerceToType(evaluateExpr(decl->init, env), decl->typeId, decl->typeAnnotation);
                } else if (!decl->isVar || decl->typeId == CT_AUTO) {
                    throw std::runtime_error("Variable '" + decl->name + "' needs an initial value");
                } else if (decl->typeId == CT_UNSUPPORTED) {
                    throw std::runtime_error("Unsupported type '" + decl->typeAnnotation + "'");
                }
                env.Define(decl->name, decl->typeAnnotation, decl->typeId, decl->isVar, std::move(value));
                return CarbonValue::Nil();
            }
            case ASTNodeType::ASSIGNMENT: {
                auto* assign = static_cast<AssignStmt*>(stmt.get());
                CarbonValue rhs = evaluateExpr(assign->expr, env);
                CarbonEnvironment::Slot& slot = env.Find(assign->target);
                if (!slot.isMutable) {
                    throw std::runtime_error("Cannot assign to '" + assign->target + "': it is a parameter or declared with let");
                }
                if (assign->op != "=") {
                    requireValue(slot.value, assign->target);
                    rhs = arith(assign->op == "+=" ? OP_ADD : OP_SUB, assign->op, slot.value, rhs);
                }
                slot.value = CarbonCoerceToType(rhs, slot.typeId, *slot.typeName);
                return CarbonValue::Nil();
            }
            case ASTNodeType::RETURN_STMT: {
                auto* ret = static_cast<ReturnStmt*>(stmt.get());
                CarbonValue v = ret->expr ? evaluateExpr(ret->expr, env) : CarbonValue::Nil();
                returned = true;
                return v;
            }
            case ASTNodeType::IF_STMT: {
                auto* ifStmt = static_cast<IfStmt*>(stmt.get());
                const bool taken = condition(ifStmt->condition, env);
                CarbonEnvironment scope(&env);
                return executeBlock(taken ? ifStmt->thenBranch : ifStmt->elseBranch, scope, returned);
            }
            case ASTNodeType::WHILE_STMT: {
                auto* whileStmt = static_cast<WhileStmt*>(stmt.get());
                CarbonEnvironment scope(&env);
                while (condition(whileStmt->condition, env)) {
                    CarbonValue r = executeBlock(whileStmt->body, scope, returned);
                    if (returned) return r;
                    scope.Clear();
                    countStep();
                }
                return CarbonValue::Nil();
            }
            case ASTNodeType::EXPR_STMT: {
                auto* exprStmt = static_cast<ExprStmt*>(stmt.get());
                evaluateExpr(exprStmt->expr, env);
                return CarbonValue::Nil();
            }
            default:
                return CarbonValue::Nil();
        }
    }

    CarbonValue evaluateExpr(const std::shared_ptr<CarbonExpr>& expr, CarbonEnvironment& env) {
        countStep();
        DepthGuard nest(evalNesting_, kMaxEvalNesting, "Maximum evaluation nesting depth exceeded");
        switch (expr->GetType()) {
            case ASTNodeType::LITERAL_EXPR: {
                auto* lit = static_cast<LiteralExpr*>(expr.get());
                if (lit->isFloat || lit->isInt) {
                    if (!lit->numericCached) {
                        if (lit->isFloat) lit->floatCache = std::strtod(lit->value.c_str(), nullptr);
                        else parseIntLiteral(*lit);
                        lit->numericCached = true;
                    }
                    if (lit->isFloat) return CarbonValue::FromFloat(lit->floatCache);
                    return CarbonValue::FromIntBits(static_cast<uint64_t>(lit->intCache),
                                                    lit->isU64 ? CarbonIntKind::U64 : CarbonIntKind::LIT);
                }
                if (lit->isBool) return CarbonValue::FromBool(lit->value == "true");
                if (lit->isString) return CarbonValue::FromString(lit->value);
                return CarbonValue::Nil();
            }
            case ASTNodeType::IDENTIFIER_EXPR: {
                auto* id = static_cast<IdentifierExpr*>(expr.get());
                const CarbonValue& v = env.Find(id->name).value;
                requireValue(v, id->name);
                return v;
            }
            case ASTNodeType::CAST_EXPR: {
                auto* cast = static_cast<CastExpr*>(expr.get());
                return coerce(evaluateExpr(cast->expr, env), cast->targetType, cast->typeId);
            }
            case ASTNodeType::UNARY_EXPR: {
                auto* unary = static_cast<UnaryExpr*>(expr.get());
                const CarbonValue v = evaluateExpr(unary->operand, env);
                if (unary->op == '!') return CarbonValue::FromBool(!truth(v));
                if (v.type == CarbonValue::Type::FLOAT) return CarbonValue::FromFloat(-v.fVal);
                if (v.type != CarbonValue::Type::INT) throw std::runtime_error("Operator '-' requires a numeric operand");
                return CarbonValue::FromIntBits(0 - static_cast<uint64_t>(v.iVal), v.intKind);
            }
            case ASTNodeType::BINARY_EXPR: {
                auto* bin = static_cast<BinaryExpr*>(expr.get());
                if (bin->opCode < 0) bin->opCode = resolveOp(bin->op);
                const int op = bin->opCode;
                if (op == OP_UNKNOWN) throw std::runtime_error("Unsupported binary operator '" + bin->op + "'");

                CarbonValue left = evaluateExpr(bin->left, env);
                // && and || short-circuit: the right side is only evaluated when needed.
                if (op == OP_LAND) {
                    if (!truth(left)) return CarbonValue::FromBool(false);
                    return CarbonValue::FromBool(condition(bin->right, env));
                }
                if (op == OP_LOR) {
                    if (truth(left)) return CarbonValue::FromBool(true);
                    return CarbonValue::FromBool(condition(bin->right, env));
                }
                CarbonValue right = evaluateExpr(bin->right, env);
                switch (op) {
                    case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV:
                    case OP_MOD: case OP_XOR: case OP_BAND: case OP_BOR: case OP_SHL: case OP_SHR:
                        return arith(op, bin->op, left, right);
                    case OP_GT: return CarbonValue::FromBool(compareValues(left, right) == 1);
                    case OP_GE: { int c = compareValues(left, right); return CarbonValue::FromBool(c == 1 || c == 0); }
                    case OP_LT: return CarbonValue::FromBool(compareValues(left, right) == -1);
                    case OP_LE: { int c = compareValues(left, right); return CarbonValue::FromBool(c == -1 || c == 0); }
                    case OP_EQ: return CarbonValue::FromBool(compareValues(left, right) == 0);
                    case OP_NE: return CarbonValue::FromBool(compareValues(left, right) != 0);
                    default: break;
                }
                throw std::runtime_error("Unsupported binary operator '" + bin->op + "'");
            }
            case ASTNodeType::CALL_EXPR: {
                auto* call = static_cast<CallExpr*>(expr.get());
                auto it = functions_.find(call->callee);
                if (it == functions_.end()) {
                    throw std::runtime_error("Function '" + call->callee + "' not found in Carbon package");
                }
                std::vector<CarbonValue> argVals;
                argVals.reserve(call->args.size());
                for (const auto& a : call->args) {
                    argVals.push_back(evaluateExpr(a, env));
                }
                return invoke(*it->second, argVals);
            }
            case ASTNodeType::CPP_CALL_EXPR: {
                // Carbon Seamless C++ Interoperability Bridge!
                auto* cppCall = static_cast<CppCallExpr*>(expr.get());
                std::vector<CarbonValue> argVals;
                argVals.reserve(cppCall->args.size());
                for (const auto& a : cppCall->args) {
                    argVals.push_back(evaluateExpr(a, env));
                }

                return callCpp(cppCall->functionName, argVals);
            }
            default:
                return CarbonValue::Nil();
        }
    }

    static void parseIntLiteral(LiteralExpr& lit) {
        errno = 0;
        if (lit.value[0] == '-') {
            lit.intCache = std::strtoll(lit.value.c_str(), nullptr, 10);
        } else {
            const unsigned long long v = std::strtoull(lit.value.c_str(), nullptr, 10);
            lit.isU64 = v > static_cast<unsigned long long>(INT64_MAX);
            lit.intCache = static_cast<int64_t>(v);
        }
        if (errno == ERANGE) throw std::runtime_error("Integer literal " + lit.value + " is too large for 64 bits");
    }

    static CarbonValue fromU64(uint64_t v) { return CarbonValue::FromIntBits(v, CarbonIntKind::U64); }

    // The C++ functions a kernel can reach through `Cpp.`.
    static CarbonValue callCpp(const std::string& name, const std::vector<CarbonValue>& args) {
        const auto expect = [&](size_t n) {
            checkArgCount(name, n, args.size());
            for (const CarbonValue& a : args) {
                if (a.type == CarbonValue::Type::STRING || a.type == CarbonValue::Type::NIL) {
                    throw std::runtime_error("Function '" + name + "' takes only numbers");
                }
            }
        };
        const auto num = [&](size_t i) { return args[i].AsNumber(); };
        const auto integer = [&](size_t i, CarbonIntKind kind, const char* typeName) {
            return CarbonCoerceToType(args[i], CT_INT_BASE + static_cast<int>(kind), typeName).iVal;
        };
        const auto port = [&](size_t i) { return static_cast<uint16_t>(integer(i, CarbonIntKind::U16, "u16")); };
        const auto byte = [&](size_t i) { return static_cast<uint8_t>(integer(i, CarbonIntKind::U8, "u8")); };
        const auto i32 = [&](size_t i) { return static_cast<int>(integer(i, CarbonIntKind::I32, "i32")); };

        if (name == "Cpp_GetNanoseconds") { expect(0); return fromU64(Cpp_GetNanoseconds()); }
        if (name == "Cpp_VectorNorm4D") {
            expect(4);
            return CarbonValue::FromFloat(Cpp_VectorNorm4D(num(0), num(1), num(2), num(3)));
        }
        if (name == "Cpp_ApplyLowPassFilter") {
            expect(3);
            return CarbonValue::FromFloat(Cpp_ApplyLowPassFilter(num(0), num(1), num(2)));
        }
        if (name == "Cpp_ZipInnerProduct4D") {
            expect(8);
            return CarbonValue::FromFloat(Cpp_ZipInnerProduct4D(num(0), num(1), num(2), num(3),
                                                                num(4), num(5), num(6), num(7)));
        }
        if (name == "Carbon_Inb") {
            expect(1);
            return CarbonValue::FromIntBits(Carbon_Inb(port(0)), CarbonIntKind::U8);
        }
        if (name == "Carbon_Outb") { expect(2); Carbon_Outb(port(0), byte(1)); return CarbonValue::Nil(); }
        if (name == "Carbon_VgaClear") { expect(1); Carbon_VgaClear(byte(0)); return CarbonValue::Nil(); }
        if (name == "Carbon_VgaWriteChar") {
            expect(4);
            Carbon_VgaWriteChar(i32(0), i32(1), static_cast<char>(byte(2)), byte(3));
            return CarbonValue::Nil();
        }
        if (name == "Carbon_GetHardwareClockNs") { expect(0); return fromU64(Carbon_GetHardwareClockNs()); }
        throw std::runtime_error("Unrecognized C++ interop function: " + name);
    }
};

#endif // CARBON_RUNTIME_HPP
