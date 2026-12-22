#ifndef CARBON_RUNTIME_HPP
#define CARBON_RUNTIME_HPP

#include "carbon_parser.hpp"
#include "../include/polyglot_bridge.h"
#include <unordered_map>
#include <iostream>
#include <functional>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>

// Integer width/signedness carried by INT values. Untyped integer literals are
// I64 and adopt the width of the typed operand they are combined with.
enum class CarbonIntKind : uint8_t { I64, I32, U32, U64 };

struct CarbonValue {
    enum class Type { NIL, BOOL, INT, FLOAT, STRING };
    Type type = Type::NIL;
    bool bVal = false;
    int64_t iVal = 0;
    double fVal = 0.0;
    std::string sVal = "";
    CarbonIntKind intKind = CarbonIntKind::I64;

    static CarbonValue FromInt(int64_t v) { CarbonValue cv; cv.type = Type::INT; cv.iVal = v; cv.fVal = static_cast<double>(v); return cv; }
    // Two's-complement wrap of bits into the given width (no signed overflow UB).
    static CarbonValue FromIntBits(uint64_t bits, CarbonIntKind kind) {
        CarbonValue cv;
        cv.type = Type::INT;
        cv.intKind = kind;
        switch (kind) {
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
            char buf[64];
            snprintf(buf, sizeof(buf), "%.6f", fVal);
            return std::string(buf);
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

inline bool CarbonIntKindFromType(const std::string& t, CarbonIntKind& kind) {
    if (t == "i32" || t == "i16" || t == "i8") { kind = CarbonIntKind::I32; return true; }
    if (t == "u32" || t == "u16" || t == "u8") { kind = CarbonIntKind::U32; return true; }
    if (t == "i64" || t == "Int") { kind = CarbonIntKind::I64; return true; }
    if (t == "u64" || t == "UInt") { kind = CarbonIntKind::U64; return true; }
    return false;
}

// Converts a value to a declared Carbon type (parameter, variable, return
// type or `as` cast). Unknown types pass the value through unchanged.
inline CarbonValue CarbonCoerceToType(const CarbonValue& v, const std::string& typeName) {
    if (typeName.empty() || typeName == "void" || typeName == "auto") return v;
    if (typeName == "f64" || typeName == "f32") {
        if (v.type == CarbonValue::Type::INT || v.type == CarbonValue::Type::FLOAT || v.type == CarbonValue::Type::BOOL)
            return CarbonValue::FromFloat(v.AsNumber());
        return v;
    }
    if (typeName == "bool") {
        if (v.type == CarbonValue::Type::STRING || v.type == CarbonValue::Type::NIL) return v;
        return CarbonValue::FromBool(v.Truthy());
    }
    CarbonIntKind kind;
    if (!CarbonIntKindFromType(typeName, kind)) return v;
    if (v.type == CarbonValue::Type::INT) return CarbonValue::FromIntBits(static_cast<uint64_t>(v.iVal), kind);
    if (v.type == CarbonValue::Type::BOOL) return CarbonValue::FromIntBits(v.bVal ? 1 : 0, kind);
    if (v.type == CarbonValue::Type::FLOAT) {
        double d = std::trunc(v.fVal);
        bool unsignedTarget = (kind == CarbonIntKind::U32 || kind == CarbonIntKind::U64);
        if (!std::isfinite(d) || d < (unsignedTarget ? 0.0 : -9223372036854775808.0) ||
            d >= (unsignedTarget ? 18446744073709551616.0 : 9223372036854775808.0)) {
            throw std::runtime_error("Float value out of range for conversion to " + typeName);
        }
        uint64_t bits = unsignedTarget ? static_cast<uint64_t>(d)
                                       : static_cast<uint64_t>(static_cast<int64_t>(d));
        return CarbonValue::FromIntBits(bits, kind);
    }
    return v;
}

class CarbonEnvironment {
public:
    explicit CarbonEnvironment(std::shared_ptr<CarbonEnvironment> parent = nullptr)
        : parent_(std::move(parent)) {}

    // Assigns to an existing variable, keeping its declared width: an INT
    // variable stays INT of the same kind, a FLOAT variable stays FLOAT.
    void Set(const std::string& name, const CarbonValue& val) {
        CarbonValue* slot = Lookup(name);
        if (!slot) {
            values_[name] = val;
            return;
        }
        if (slot->type == CarbonValue::Type::INT && val.type == CarbonValue::Type::INT) {
            *slot = CarbonValue::FromIntBits(static_cast<uint64_t>(val.iVal), slot->intKind);
        } else if (slot->type == CarbonValue::Type::FLOAT && val.type == CarbonValue::Type::INT) {
            *slot = CarbonValue::FromFloat(val.AsNumber());
        } else {
            *slot = val;
        }
    }

    void Define(const std::string& name, CarbonValue val) {
        values_[name] = std::move(val);
    }

    bool Get(const std::string& name, CarbonValue& out) const {
        const CarbonValue* v = const_cast<CarbonEnvironment*>(this)->Lookup(name);
        if (!v) return false;
        out = *v;
        return true;
    }

    CarbonValue* Lookup(const std::string& name) {
        for (CarbonEnvironment* env = this; env; env = env->parent_.get()) {
            auto it = env->values_.find(name);
            if (it != env->values_.end()) return &it->second;
        }
        return nullptr;
    }

private:
    std::unordered_map<std::string, CarbonValue> values_;
    std::shared_ptr<CarbonEnvironment> parent_;
};

class CarbonInterpreter {
public:
    static constexpr int kMaxCallDepth = 1000;
    static constexpr int kMaxEvalNesting = 4000;

    explicit CarbonInterpreter(CarbonSourceFile ast)
        : ast_(std::move(ast)) {
        for (const auto& fn : ast_.functions) {
            functions_[fn->name] = fn;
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

    CarbonValue invoke(const FunctionDecl& fn, const std::vector<CarbonValue>& args) {
        DepthGuard guard(callDepth_, kMaxCallDepth, "Maximum call depth exceeded (1000 nested calls)");
        auto env = std::make_shared<CarbonEnvironment>();
        for (size_t i = 0; i < fn.params.size() && i < args.size(); ++i) {
            env->Define(fn.params[i].name, CarbonCoerceToType(args[i], fn.params[i].type));
        }
        CarbonValue result = CarbonValue::Nil();
        bool returned = false;
        for (const auto& stmt : fn.body) {
            result = executeStatement(stmt, env, returned);
            if (returned) break;
        }
        return returned ? CarbonCoerceToType(result, fn.returnType) : result;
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

    static bool isSignedKind(CarbonIntKind k) { return k == CarbonIntKind::I64 || k == CarbonIntKind::I32; }
    static int bitWidth(CarbonIntKind k) { return (k == CarbonIntKind::I32 || k == CarbonIntKind::U32) ? 32 : 64; }

    static CarbonValue intArith(int op, const CarbonValue& l, const CarbonValue& r) {
        CarbonIntKind kind = (l.intKind != CarbonIntKind::I64) ? l.intKind : r.intKind;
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
                if (r.iVal == 0) {
                    throw std::runtime_error(op == OP_DIV ? "Division by zero in Carbon expression"
                                                          : "Modulo by zero in Carbon expression");
                }
                if (isSignedKind(kind)) {
                    const int64_t x = l.iVal, y = r.iVal;
                    if (x == INT64_MIN && y == -1) {
                        return CarbonValue::FromIntBits(op == OP_DIV ? static_cast<uint64_t>(x) : 0, kind);
                    }
                    return CarbonValue::FromIntBits(static_cast<uint64_t>(op == OP_DIV ? x / y : x % y), kind);
                }
                return CarbonValue::FromIntBits(op == OP_DIV ? a / b : a % b, kind);
            }
            case OP_SHL:
            case OP_SHR: {
                const int width = bitWidth(kind);
                if (r.iVal < 0 || r.iVal >= width) {
                    throw std::runtime_error("Invalid shift count " + std::to_string(r.iVal) + " out of range for " +
                                             std::to_string(width) + "-bit integer");
                }
                const unsigned n = static_cast<unsigned>(r.iVal);
                if (op == OP_SHL) return CarbonValue::FromIntBits(a << n, kind);
                if (isSignedKind(kind)) {
                    return CarbonValue::FromIntBits(static_cast<uint64_t>(l.iVal >> n), kind);
                }
                return CarbonValue::FromIntBits(a >> n, kind);
            }
            default: break;
        }
        throw std::runtime_error("Unsupported integer operator");
    }

    static int compareValues(const CarbonValue& l, const CarbonValue& r) {
        if (l.type == CarbonValue::Type::INT && r.type == CarbonValue::Type::INT) {
            if (l.intKind == CarbonIntKind::U64 || r.intKind == CarbonIntKind::U64) {
                const uint64_t a = static_cast<uint64_t>(l.iVal), b = static_cast<uint64_t>(r.iVal);
                return a < b ? -1 : (a > b ? 1 : 0);
            }
            return l.iVal < r.iVal ? -1 : (l.iVal > r.iVal ? 1 : 0);
        }
        const double a = l.AsNumber(), b = r.AsNumber();
        if (a < b) return -1;
        if (a > b) return 1;
        if (a == b) return 0;
        return 2;  // unordered (NaN)
    }

    CarbonValue executeBlock(const std::vector<std::shared_ptr<CarbonStmt>>& stmts,
                             const std::shared_ptr<CarbonEnvironment>& env, bool& returned) {
        for (const auto& s : stmts) {
            CarbonValue r = executeStatement(s, env, returned);
            if (returned) return r;
        }
        return CarbonValue::Nil();
    }

    CarbonValue executeStatement(const std::shared_ptr<CarbonStmt>& stmt,
                                 const std::shared_ptr<CarbonEnvironment>& env, bool& returned) {
        countStep();
        DepthGuard nest(evalNesting_, kMaxEvalNesting, "Maximum evaluation nesting depth exceeded");
        switch (stmt->GetType()) {
            case ASTNodeType::VARIABLE_DECL: {
                auto* decl = static_cast<VariableDeclStmt*>(stmt.get());
                CarbonValue initVal = decl->init ? evaluateExpr(decl->init, env) : CarbonValue::Nil();
                if (decl->init) initVal = CarbonCoerceToType(initVal, decl->typeAnnotation);
                env->Define(decl->name, std::move(initVal));
                return CarbonValue::Nil();
            }
            case ASTNodeType::ASSIGNMENT: {
                auto* assign = static_cast<AssignStmt*>(stmt.get());
                CarbonValue rhs = evaluateExpr(assign->expr, env);
                if (assign->op == "=") {
                    env->Set(assign->target, rhs);
                } else if (assign->op == "+=" || assign->op == "-=") {
                    CarbonValue cur;
                    env->Get(assign->target, cur);
                    const bool add = assign->op == "+=";
                    if (cur.type == CarbonValue::Type::FLOAT || rhs.type == CarbonValue::Type::FLOAT) {
                        env->Set(assign->target, CarbonValue::FromFloat(add ? cur.AsNumber() + rhs.AsNumber()
                                                                            : cur.AsNumber() - rhs.AsNumber()));
                    } else {
                        env->Set(assign->target, intArith(add ? OP_ADD : OP_SUB, cur, rhs));
                    }
                }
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
                if (evaluateExpr(ifStmt->condition, env).Truthy()) {
                    return executeBlock(ifStmt->thenBranch, env, returned);
                }
                return executeBlock(ifStmt->elseBranch, env, returned);
            }
            case ASTNodeType::WHILE_STMT: {
                auto* whileStmt = static_cast<WhileStmt*>(stmt.get());
                while (evaluateExpr(whileStmt->condition, env).Truthy()) {
                    CarbonValue r = executeBlock(whileStmt->body, env, returned);
                    if (returned) return r;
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

    CarbonValue evaluateExpr(const std::shared_ptr<CarbonExpr>& expr, const std::shared_ptr<CarbonEnvironment>& env) {
        countStep();
        DepthGuard nest(evalNesting_, kMaxEvalNesting, "Maximum evaluation nesting depth exceeded");
        switch (expr->GetType()) {
            case ASTNodeType::LITERAL_EXPR: {
                auto* lit = static_cast<LiteralExpr*>(expr.get());
                if (lit->isFloat || lit->isInt) {
                    if (!lit->numericCached) {
                        if (lit->isFloat) lit->floatCache = std::stod(lit->value);
                        else lit->intCache = std::stoll(lit->value);
                        lit->numericCached = true;
                    }
                    return lit->isFloat ? CarbonValue::FromFloat(lit->floatCache) : CarbonValue::FromInt(lit->intCache);
                }
                if (lit->isBool) return CarbonValue::FromBool(lit->value == "true");
                if (lit->isString) return CarbonValue::FromString(lit->value);
                return CarbonValue::Nil();
            }
            case ASTNodeType::IDENTIFIER_EXPR: {
                auto* id = static_cast<IdentifierExpr*>(expr.get());
                if (const CarbonValue* v = env->Lookup(id->name)) return *v;
                throw std::runtime_error("Undefined variable '" + id->name + "'");
            }
            case ASTNodeType::CAST_EXPR: {
                auto* cast = static_cast<CastExpr*>(expr.get());
                return CarbonCoerceToType(evaluateExpr(cast->expr, env), cast->targetType);
            }
            case ASTNodeType::BINARY_EXPR: {
                auto* bin = static_cast<BinaryExpr*>(expr.get());
                if (bin->opCode < 0) bin->opCode = resolveOp(bin->op);
                const int op = bin->opCode;
                if (op == OP_UNKNOWN) throw std::runtime_error("Unsupported binary operator '" + bin->op + "'");

                CarbonValue left = evaluateExpr(bin->left, env);
                // && and || short-circuit: the right side is only evaluated when needed.
                if (op == OP_LAND) {
                    if (!left.Truthy()) return CarbonValue::FromBool(false);
                    return CarbonValue::FromBool(evaluateExpr(bin->right, env).Truthy());
                }
                if (op == OP_LOR) {
                    if (left.Truthy()) return CarbonValue::FromBool(true);
                    return CarbonValue::FromBool(evaluateExpr(bin->right, env).Truthy());
                }
                CarbonValue right = evaluateExpr(bin->right, env);
                const bool anyFloat = left.type == CarbonValue::Type::FLOAT || right.type == CarbonValue::Type::FLOAT;

                switch (op) {
                    case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV:
                        if (anyFloat) {
                            const double a = left.AsNumber(), b = right.AsNumber();
                            if (op == OP_ADD) return CarbonValue::FromFloat(a + b);
                            if (op == OP_SUB) return CarbonValue::FromFloat(a - b);
                            if (op == OP_MUL) return CarbonValue::FromFloat(a * b);
                            if (b == 0.0) throw std::runtime_error("Division by zero in Carbon expression");
                            return CarbonValue::FromFloat(a / b);
                        }
                        return intArith(op, left, right);
                    case OP_MOD: case OP_XOR: case OP_BAND: case OP_BOR: case OP_SHL: case OP_SHR:
                        if (anyFloat) {
                            throw std::runtime_error("Operator '" + bin->op + "' requires integer operands");
                        }
                        return intArith(op, left, right);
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

                if (cppCall->functionName == "Cpp_GetNanoseconds") {
                    return CarbonValue::FromInt(Cpp_GetNanoseconds());
                } else if (cppCall->functionName == "Cpp_VectorNorm4D") {
                    double x = argVals.size() > 0 ? argVals[0].AsNumber() : 0.0;
                    double y = argVals.size() > 1 ? argVals[1].AsNumber() : 0.0;
                    double z = argVals.size() > 2 ? argVals[2].AsNumber() : 0.0;
                    double w = argVals.size() > 3 ? argVals[3].AsNumber() : 0.0;
                    return CarbonValue::FromFloat(Cpp_VectorNorm4D(x, y, z, w));
                } else if (cppCall->functionName == "Cpp_ApplyLowPassFilter") {
                    double cur = argVals.size() > 0 ? argVals[0].AsNumber() : 0.0;
                    double prev = argVals.size() > 1 ? argVals[1].AsNumber() : 0.0;
                    double alpha = argVals.size() > 2 ? argVals[2].AsNumber() : 0.5;
                    return CarbonValue::FromFloat(Cpp_ApplyLowPassFilter(cur, prev, alpha));
                } else if (cppCall->functionName == "Cpp_ZipInnerProduct4D") {
                    double a0 = argVals.size() > 0 ? argVals[0].AsNumber() : 0.0;
                    double a1 = argVals.size() > 1 ? argVals[1].AsNumber() : 0.0;
                    double a2 = argVals.size() > 2 ? argVals[2].AsNumber() : 0.0;
                    double a3 = argVals.size() > 3 ? argVals[3].AsNumber() : 0.0;
                    double b0 = argVals.size() > 4 ? argVals[4].AsNumber() : 0.0;
                    double b1 = argVals.size() > 5 ? argVals[5].AsNumber() : 0.0;
                    double b2 = argVals.size() > 6 ? argVals[6].AsNumber() : 0.0;
                    double b3 = argVals.size() > 7 ? argVals[7].AsNumber() : 0.0;
                    return CarbonValue::FromFloat(Cpp_ZipInnerProduct4D(a0, a1, a2, a3, b0, b1, b2, b3));
                }

                throw std::runtime_error("Unrecognized C++ interop function: " + cppCall->functionName);
            }
            default:
                return CarbonValue::Nil();
        }
    }
};

#endif // CARBON_RUNTIME_HPP
