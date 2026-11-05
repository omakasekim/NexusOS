#ifndef CARBON_RUNTIME_HPP
#define CARBON_RUNTIME_HPP

#include "carbon_parser.hpp"
#include "../include/polyglot_bridge.h"
#include <unordered_map>
#include <iostream>
#include <functional>
#include <chrono>

struct CarbonValue {
    enum class Type { NIL, BOOL, INT, FLOAT, STRING };
    Type type = Type::NIL;
    bool bVal = false;
    int64_t iVal = 0;
    double fVal = 0.0;
    std::string sVal = "";

    static CarbonValue FromInt(int64_t v) { CarbonValue cv; cv.type = Type::INT; cv.iVal = v; cv.fVal = static_cast<double>(v); return cv; }
    static CarbonValue FromFloat(double v) { CarbonValue cv; cv.type = Type::FLOAT; cv.fVal = v; cv.iVal = static_cast<int64_t>(v); return cv; }
    static CarbonValue FromBool(bool v) { CarbonValue cv; cv.type = Type::BOOL; cv.bVal = v; return cv; }
    static CarbonValue FromString(std::string v) { CarbonValue cv; cv.type = Type::STRING; cv.sVal = std::move(v); return cv; }
    static CarbonValue Nil() { return CarbonValue(); }

    double AsNumber() const {
        if (type == Type::FLOAT) return fVal;
        if (type == Type::INT) return static_cast<double>(iVal);
        if (type == Type::BOOL) return bVal ? 1.0 : 0.0;
        return 0.0;
    }

    std::string ToString() const {
        if (type == Type::FLOAT) {
            char buf[64];
            snprintf(buf, sizeof(buf), "%.6f", fVal);
            return std::string(buf);
        }
        if (type == Type::INT) return std::to_string(iVal);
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

class CarbonEnvironment {
public:
    explicit CarbonEnvironment(std::shared_ptr<CarbonEnvironment> parent = nullptr)
        : parent_(parent) {}

    void Set(const std::string& name, CarbonValue val) {
        if (values_.find(name) != values_.end()) {
            values_[name] = val;
            return;
        }
        if (parent_) {
            parent_->Set(name, val);
            return;
        }
        values_[name] = val;
    }

    void Define(const std::string& name, CarbonValue val) {
        values_[name] = val;
    }

    bool Get(const std::string& name, CarbonValue& out) const {
        auto it = values_.find(name);
        if (it != values_.end()) {
            out = it->second;
            return true;
        }
        if (parent_) {
            return parent_->Get(name, out);
        }
        return false;
    }

private:
    std::unordered_map<std::string, CarbonValue> values_;
    std::shared_ptr<CarbonEnvironment> parent_;
};

class CarbonInterpreter {
public:
    explicit CarbonInterpreter(CarbonSourceFile ast)
        : ast_(std::move(ast)), stepsExecuted_(0) {
        for (const auto& fn : ast_.functions) {
            functions_[fn->name] = fn;
        }
    }

    ExecutionResult CallFunction(const std::string& name, const std::vector<CarbonValue>& args) {
        auto it = functions_.find(name);
        if (it == functions_.end()) {
            return {false, CarbonValue::Nil(), "Function '" + name + "' not found in Carbon package", 0, 0};
        }

        auto fn = it->second;
        auto env = std::make_shared<CarbonEnvironment>();

        for (size_t i = 0; i < fn->params.size() && i < args.size(); ++i) {
            env->Define(fn->params[i].name, args[i]);
        }

        stepsExecuted_ = 0;
        auto start = std::chrono::high_resolution_clock::now();

        try {
            CarbonValue result = CarbonValue::Nil();
            bool returned = false;
            for (const auto& stmt : fn->body) {
                result = executeStatement(stmt, env, returned);
                if (returned) break;
            }
            auto end = std::chrono::high_resolution_clock::now();
            uint64_t elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            return {true, result, "", elapsed, stepsExecuted_};
        } catch (const std::exception& e) {
            auto end = std::chrono::high_resolution_clock::now();
            uint64_t elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            return {false, CarbonValue::Nil(), e.what(), elapsed, stepsExecuted_};
        }
    }

private:
    CarbonSourceFile ast_;
    std::unordered_map<std::string, std::shared_ptr<FunctionDecl>> functions_;
    uint64_t stepsExecuted_;

    CarbonValue executeStatement(const std::shared_ptr<CarbonStmt>& stmt, std::shared_ptr<CarbonEnvironment> env, bool& returned) {
        stepsExecuted_++;
        switch (stmt->GetType()) {
            case ASTNodeType::VARIABLE_DECL: {
                auto decl = std::static_pointer_cast<VariableDeclStmt>(stmt);
                CarbonValue initVal = decl->init ? evaluateExpr(decl->init, env) : CarbonValue::Nil();
                env->Define(decl->name, initVal);
                return CarbonValue::Nil();
            }
            case ASTNodeType::ASSIGNMENT: {
                auto assign = std::static_pointer_cast<AssignStmt>(stmt);
                CarbonValue rhs = evaluateExpr(assign->expr, env);
                if (assign->op == "=") {
                    env->Set(assign->target, rhs);
                } else if (assign->op == "+=") {
                    CarbonValue cur;
                    env->Get(assign->target, cur);
                    if (cur.type == CarbonValue::Type::FLOAT || rhs.type == CarbonValue::Type::FLOAT) {
                        env->Set(assign->target, CarbonValue::FromFloat(cur.AsNumber() + rhs.AsNumber()));
                    } else {
                        env->Set(assign->target, CarbonValue::FromInt(cur.iVal + rhs.iVal));
                    }
                } else if (assign->op == "-=") {
                    CarbonValue cur;
                    env->Get(assign->target, cur);
                    if (cur.type == CarbonValue::Type::FLOAT || rhs.type == CarbonValue::Type::FLOAT) {
                        env->Set(assign->target, CarbonValue::FromFloat(cur.AsNumber() - rhs.AsNumber()));
                    } else {
                        env->Set(assign->target, CarbonValue::FromInt(cur.iVal - rhs.iVal));
                    }
                }
                return CarbonValue::Nil();
            }
            case ASTNodeType::RETURN_STMT: {
                auto ret = std::static_pointer_cast<ReturnStmt>(stmt);
                returned = true;
                return ret->expr ? evaluateExpr(ret->expr, env) : CarbonValue::Nil();
            }
            case ASTNodeType::IF_STMT: {
                auto ifStmt = std::static_pointer_cast<IfStmt>(stmt);
                CarbonValue cond = evaluateExpr(ifStmt->condition, env);
                bool isTrue = (cond.type == CarbonValue::Type::BOOL) ? cond.bVal : (cond.AsNumber() != 0.0);
                if (isTrue) {
                    for (const auto& s : ifStmt->thenBranch) {
                        CarbonValue r = executeStatement(s, env, returned);
                        if (returned) return r;
                    }
                } else {
                    for (const auto& s : ifStmt->elseBranch) {
                        CarbonValue r = executeStatement(s, env, returned);
                        if (returned) return r;
                    }
                }
                return CarbonValue::Nil();
            }
            case ASTNodeType::WHILE_STMT: {
                auto whileStmt = std::static_pointer_cast<WhileStmt>(stmt);
                while (true) {
                    CarbonValue cond = evaluateExpr(whileStmt->condition, env);
                    bool isTrue = (cond.type == CarbonValue::Type::BOOL) ? cond.bVal : (cond.AsNumber() != 0.0);
                    if (!isTrue) break;
                    for (const auto& s : whileStmt->body) {
                        CarbonValue r = executeStatement(s, env, returned);
                        if (returned) return r;
                    }
                }
                return CarbonValue::Nil();
            }
            case ASTNodeType::EXPR_STMT: {
                auto exprStmt = std::static_pointer_cast<ExprStmt>(stmt);
                evaluateExpr(exprStmt->expr, env);
                return CarbonValue::Nil();
            }
            default:
                return CarbonValue::Nil();
        }
    }

    CarbonValue evaluateExpr(const std::shared_ptr<CarbonExpr>& expr, std::shared_ptr<CarbonEnvironment> env) {
        stepsExecuted_++;
        switch (expr->GetType()) {
            case ASTNodeType::LITERAL_EXPR: {
                auto lit = std::static_pointer_cast<LiteralExpr>(expr);
                if (lit->isFloat) return CarbonValue::FromFloat(std::stod(lit->value));
                if (lit->isInt) return CarbonValue::FromInt(std::stoll(lit->value));
                if (lit->isBool) return CarbonValue::FromBool(lit->value == "true");
                if (lit->isString) return CarbonValue::FromString(lit->value);
                return CarbonValue::Nil();
            }
            case ASTNodeType::IDENTIFIER_EXPR: {
                auto id = std::static_pointer_cast<IdentifierExpr>(expr);
                CarbonValue val;
                if (env->Get(id->name, val)) {
                    return val;
                }
                throw std::runtime_error("Undefined variable '" + id->name + "'");
            }
            case ASTNodeType::CAST_EXPR: {
                auto cast = std::static_pointer_cast<CastExpr>(expr);
                CarbonValue val = evaluateExpr(cast->expr, env);
                if (cast->targetType == "f64" || cast->targetType == "f32") {
                    return CarbonValue::FromFloat(val.AsNumber());
                } else if (cast->targetType == "i32" || cast->targetType == "i64" || cast->targetType == "u32" || cast->targetType == "u64") {
                    return CarbonValue::FromInt(static_cast<int64_t>(val.AsNumber()));
                }
                return val;
            }
            case ASTNodeType::BINARY_EXPR: {
                auto bin = std::static_pointer_cast<BinaryExpr>(expr);
                CarbonValue left = evaluateExpr(bin->left, env);
                CarbonValue right = evaluateExpr(bin->right, env);

                if (bin->op == "+") {
                    if (left.type == CarbonValue::Type::FLOAT || right.type == CarbonValue::Type::FLOAT)
                        return CarbonValue::FromFloat(left.AsNumber() + right.AsNumber());
                    return CarbonValue::FromInt(left.iVal + right.iVal);
                }
                if (bin->op == "-") {
                    if (left.type == CarbonValue::Type::FLOAT || right.type == CarbonValue::Type::FLOAT)
                        return CarbonValue::FromFloat(left.AsNumber() - right.AsNumber());
                    return CarbonValue::FromInt(left.iVal - right.iVal);
                }
                if (bin->op == "*") {
                    if (left.type == CarbonValue::Type::FLOAT || right.type == CarbonValue::Type::FLOAT)
                        return CarbonValue::FromFloat(left.AsNumber() * right.AsNumber());
                    return CarbonValue::FromInt(left.iVal * right.iVal);
                }
                if (bin->op == "/") {
                    double r = right.AsNumber();
                    if (r == 0.0) throw std::runtime_error("Division by zero in Carbon expression");
                    if (left.type == CarbonValue::Type::FLOAT || right.type == CarbonValue::Type::FLOAT)
                        return CarbonValue::FromFloat(left.AsNumber() / r);
                    return CarbonValue::FromInt(left.iVal / right.iVal);
                }
                if (bin->op == "%") {
                    return CarbonValue::FromInt(left.iVal % right.iVal);
                }
                if (bin->op == "^") {
                    return CarbonValue::FromInt(left.iVal ^ right.iVal);
                }
                if (bin->op == "&" || bin->op == "&&") {
                    if (bin->op == "&") return CarbonValue::FromInt(left.iVal & right.iVal);
                    return CarbonValue::FromBool(left.AsNumber() != 0 && right.AsNumber() != 0);
                }
                if (bin->op == "|" || bin->op == "||") {
                    if (bin->op == "|") return CarbonValue::FromInt(left.iVal | right.iVal);
                    return CarbonValue::FromBool(left.AsNumber() != 0 || right.AsNumber() != 0);
                }
                if (bin->op == "<<") {
                    return CarbonValue::FromInt(left.iVal << right.iVal);
                }
                if (bin->op == ">>") {
                    return CarbonValue::FromInt(left.iVal >> right.iVal);
                }
                if (bin->op == ">") return CarbonValue::FromBool(left.AsNumber() > right.AsNumber());
                if (bin->op == ">=") return CarbonValue::FromBool(left.AsNumber() >= right.AsNumber());
                if (bin->op == "<") return CarbonValue::FromBool(left.AsNumber() < right.AsNumber());
                if (bin->op == "<=") return CarbonValue::FromBool(left.AsNumber() <= right.AsNumber());
                if (bin->op == "==") return CarbonValue::FromBool(left.AsNumber() == right.AsNumber());
                if (bin->op == "!=") return CarbonValue::FromBool(left.AsNumber() != right.AsNumber());
                throw std::runtime_error("Unsupported binary operator '" + bin->op + "'");
            }
            case ASTNodeType::CALL_EXPR: {
                auto call = std::static_pointer_cast<CallExpr>(expr);
                std::vector<CarbonValue> argVals;
                for (const auto& a : call->args) {
                    argVals.push_back(evaluateExpr(a, env));
                }
                auto res = CallFunction(call->callee, argVals);
                if (!res.success) throw std::runtime_error(res.error);
                return res.value;
            }
            case ASTNodeType::CPP_CALL_EXPR: {
                // Carbon Seamless C++ Interoperability Bridge!
                auto cppCall = std::static_pointer_cast<CppCallExpr>(expr);
                std::vector<CarbonValue> argVals;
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
