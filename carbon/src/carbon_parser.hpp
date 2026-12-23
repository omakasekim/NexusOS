#ifndef CARBON_PARSER_HPP
#define CARBON_PARSER_HPP

#include "carbon_lexer.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <sstream>

// Limits that keep hostile or generated source (the gateway runs user
// snippets) from overflowing the native stack in the parser or interpreter.
constexpr int kMaxParseNesting = 256;   // nested (), calls and casts while parsing
constexpr int kMaxBlockNesting = 128;   // nested if/while blocks
constexpr int kMaxExprDepth = 1000;     // depth of a single expression tree

// Forward declarations of AST Nodes
class CarbonASTVisitor;

enum class ASTNodeType {
    PACKAGE,
    IMPORT,
    FUNCTION,
    VARIABLE_DECL,
    ASSIGNMENT,
    IF_STMT,
    WHILE_STMT,
    RETURN_STMT,
    EXPR_STMT,
    CHOICE_DECL,
    CLASS_DECL,
    BINARY_EXPR,
    UNARY_EXPR,
    LITERAL_EXPR,
    IDENTIFIER_EXPR,
    CALL_EXPR,
    CPP_CALL_EXPR,
    CAST_EXPR
};

inline std::string CarbonJsonEscape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 2);
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

struct ASTNode {
    virtual ~ASTNode() = default;
    virtual ASTNodeType GetType() const = 0;
    virtual std::string ToJSON() const = 0;
};

// Expression base node
struct CarbonExpr : public ASTNode {
    int depth = 1;  // height of this expression tree
};

struct LiteralExpr : public CarbonExpr {
    std::string value;
    bool isFloat = false;
    bool isInt = false;
    bool isBool = false;
    bool isString = false;
    // Numeric value parsed once on first evaluation.
    mutable bool numericCached = false;
    mutable int64_t intCache = 0;
    mutable bool isU64 = false;  // literal above the i64 range
    mutable double floatCache = 0.0;

    ASTNodeType GetType() const override { return ASTNodeType::LITERAL_EXPR; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"Literal\",\"val\":\"" << CarbonJsonEscape(value) << "\"}";
        return ss.str();
    }
};

struct IdentifierExpr : public CarbonExpr {
    std::string name;

    ASTNodeType GetType() const override { return ASTNodeType::IDENTIFIER_EXPR; }
    std::string ToJSON() const override {
        return "{\"type\":\"Identifier\",\"name\":\"" + name + "\"}";
    }
};

struct BinaryExpr : public CarbonExpr {
    std::string op;
    mutable int opCode = -1;  // resolved from op by the interpreter on first use
    std::shared_ptr<CarbonExpr> left;
    std::shared_ptr<CarbonExpr> right;

    ASTNodeType GetType() const override { return ASTNodeType::BINARY_EXPR; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"BinaryExpr\",\"op\":\"" << op << "\",\"left\":"
           << left->ToJSON() << ",\"right\":" << right->ToJSON() << "}";
        return ss.str();
    }
};

struct UnaryExpr : public CarbonExpr {
    char op = '-';  // '-' or '!'
    std::shared_ptr<CarbonExpr> operand;

    ASTNodeType GetType() const override { return ASTNodeType::UNARY_EXPR; }
    std::string ToJSON() const override {
        return std::string("{\"type\":\"UnaryExpr\",\"op\":\"") + op + "\",\"operand\":" + operand->ToJSON() + "}";
    }
};

struct CastExpr : public CarbonExpr {
    std::shared_ptr<CarbonExpr> expr;
    std::string targetType;
    mutable int typeId = -1;  // resolved from targetType by the interpreter on first use

    ASTNodeType GetType() const override { return ASTNodeType::CAST_EXPR; }
    std::string ToJSON() const override {
        return "{\"type\":\"Cast\",\"target\":\"" + CarbonJsonEscape(targetType) + "\",\"expr\":" + expr->ToJSON() + "}";
    }
};

struct CallExpr : public CarbonExpr {
    std::string callee;
    std::vector<std::shared_ptr<CarbonExpr>> args;

    ASTNodeType GetType() const override { return ASTNodeType::CALL_EXPR; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"Call\",\"callee\":\"" << callee << "\",\"args\":[";
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) ss << ",";
            ss << args[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

struct CppCallExpr : public CarbonExpr {
    std::string functionName;
    std::vector<std::shared_ptr<CarbonExpr>> args;

    ASTNodeType GetType() const override { return ASTNodeType::CPP_CALL_EXPR; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"CppInteropCall\",\"fn\":\"" << functionName << "\",\"args\":[";
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) ss << ",";
            ss << args[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

// Statements
struct CarbonStmt : public ASTNode {};

struct VariableDeclStmt : public CarbonStmt {
    bool isVar; // true = var (mutable), false = let (constant)
    std::string name;
    std::string typeAnnotation;
    mutable int typeId = -1;  // resolved from typeAnnotation by the interpreter on first use
    std::shared_ptr<CarbonExpr> init;

    ASTNodeType GetType() const override { return ASTNodeType::VARIABLE_DECL; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"VarDecl\",\"kind\":\"" << (isVar ? "var" : "let")
           << "\",\"name\":\"" << name << "\",\"dataType\":\"" << CarbonJsonEscape(typeAnnotation) << "\"";
        if (init) {
            ss << ",\"init\":" << init->ToJSON();
        }
        ss << "}";
        return ss.str();
    }
};

struct AssignStmt : public CarbonStmt {
    std::string target;
    std::string op;
    std::shared_ptr<CarbonExpr> expr;

    ASTNodeType GetType() const override { return ASTNodeType::ASSIGNMENT; }
    std::string ToJSON() const override {
        return "{\"type\":\"Assignment\",\"target\":\"" + target + "\",\"op\":\"" + op + "\",\"expr\":" + expr->ToJSON() + "}";
    }
};

struct ReturnStmt : public CarbonStmt {
    std::shared_ptr<CarbonExpr> expr;

    ASTNodeType GetType() const override { return ASTNodeType::RETURN_STMT; }
    std::string ToJSON() const override {
        return "{\"type\":\"Return\",\"expr\":" + (expr ? expr->ToJSON() : "null") + "}";
    }
};

struct IfStmt : public CarbonStmt {
    std::shared_ptr<CarbonExpr> condition;
    std::vector<std::shared_ptr<CarbonStmt>> thenBranch;
    std::vector<std::shared_ptr<CarbonStmt>> elseBranch;

    ASTNodeType GetType() const override { return ASTNodeType::IF_STMT; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"If\",\"cond\":" << condition->ToJSON() << ",\"then\":[";
        for (size_t i = 0; i < thenBranch.size(); ++i) {
            if (i > 0) ss << ",";
            ss << thenBranch[i]->ToJSON();
        }
        ss << "],\"else\":[";
        for (size_t i = 0; i < elseBranch.size(); ++i) {
            if (i > 0) ss << ",";
            ss << elseBranch[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

struct WhileStmt : public CarbonStmt {
    std::shared_ptr<CarbonExpr> condition;
    std::vector<std::shared_ptr<CarbonStmt>> body;

    ASTNodeType GetType() const override { return ASTNodeType::WHILE_STMT; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"While\",\"cond\":" << condition->ToJSON() << ",\"body\":[";
        for (size_t i = 0; i < body.size(); ++i) {
            if (i > 0) ss << ",";
            ss << body[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

struct ExprStmt : public CarbonStmt {
    std::shared_ptr<CarbonExpr> expr;

    ASTNodeType GetType() const override { return ASTNodeType::EXPR_STMT; }
    std::string ToJSON() const override {
        return "{\"type\":\"ExprStmt\",\"expr\":" + expr->ToJSON() + "}";
    }
};

// Declarations
struct Parameter {
    std::string name;
    std::string type;
    mutable int typeId = -1;  // resolved from type by the interpreter on first use
};

struct FunctionDecl : public ASTNode {
    std::string name;
    std::vector<Parameter> params;
    std::string returnType;
    mutable int returnTypeId = -1;  // resolved from returnType by the interpreter on first use
    std::vector<std::shared_ptr<CarbonStmt>> body;

    ASTNodeType GetType() const override { return ASTNodeType::FUNCTION; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"Function\",\"name\":\"" << name << "\",\"ret\":\"" << CarbonJsonEscape(returnType) << "\",\"params\":[";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i > 0) ss << ",";
            ss << "{\"name\":\"" << params[i].name << "\",\"type\":\"" << CarbonJsonEscape(params[i].type) << "\"}";
        }
        ss << "],\"body\":[";
        for (size_t i = 0; i < body.size(); ++i) {
            if (i > 0) ss << ",";
            ss << body[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

struct PackageDecl : public ASTNode {
    std::string name;
    std::string role; // api / impl

    ASTNodeType GetType() const override { return ASTNodeType::PACKAGE; }
    std::string ToJSON() const override {
        return "{\"type\":\"Package\",\"name\":\"" + CarbonJsonEscape(name) + "\",\"role\":\"" + role + "\"}";
    }
};

struct ImportDecl : public ASTNode {
    std::string kind; // "Cpp" or Carbon package
    std::string libraryPath;

    ASTNodeType GetType() const override { return ASTNodeType::IMPORT; }
    std::string ToJSON() const override {
        return "{\"type\":\"Import\",\"kind\":\"" + kind + "\",\"library\":\"" + CarbonJsonEscape(libraryPath) + "\"}";
    }
};

struct ChoiceDecl : public ASTNode {
    std::string name;
    std::vector<std::string> variants;

    ASTNodeType GetType() const override { return ASTNodeType::CHOICE_DECL; }
    std::string ToJSON() const override {
        std::stringstream ss;
        ss << "{\"type\":\"Choice\",\"name\":\"" << name << "\",\"variants\":[";
        for (size_t i = 0; i < variants.size(); ++i) {
            if (i > 0) ss << ",";
            ss << "\"" << CarbonJsonEscape(variants[i]) << "\"";
        }
        ss << "]}";
        return ss.str();
    }
};

struct CarbonSourceFile {
    std::shared_ptr<PackageDecl> package;
    std::vector<std::shared_ptr<ImportDecl>> imports;
    std::vector<std::shared_ptr<ChoiceDecl>> choices;
    std::vector<std::shared_ptr<FunctionDecl>> functions;

    std::string ToJSON() const {
        std::stringstream ss;
        ss << "{\"package\":" << (package ? package->ToJSON() : "null") << ",\"imports\":[";
        for (size_t i = 0; i < imports.size(); ++i) {
            if (i > 0) ss << ",";
            ss << imports[i]->ToJSON();
        }
        ss << "],\"choices\":[";
        for (size_t i = 0; i < choices.size(); ++i) {
            if (i > 0) ss << ",";
            ss << choices[i]->ToJSON();
        }
        ss << "],\"functions\":[";
        for (size_t i = 0; i < functions.size(); ++i) {
            if (i > 0) ss << ",";
            ss << functions[i]->ToJSON();
        }
        ss << "]}";
        return ss.str();
    }
};

// Parser implementation
class CarbonParser {
public:
    explicit CarbonParser(std::vector<CarbonToken> tokens)
        : tokens_(std::move(tokens)), pos_(0) {}

    CarbonSourceFile Parse() {
        CarbonSourceFile file;

        while (!isAtEnd()) {
            if (check(CarbonTokenType::PACKAGE)) {
                file.package = parsePackage();
            } else if (check(CarbonTokenType::IMPORT)) {
                file.imports.push_back(parseImport());
            } else if (check(CarbonTokenType::CHOICE)) {
                file.choices.push_back(parseChoice());
            } else if (check(CarbonTokenType::FN)) {
                file.functions.push_back(parseFunction());
            } else if (check(CarbonTokenType::CLASS)) {
                skipClass();
            } else if (!match(CarbonTokenType::SEMICOLON)) {
                throw std::runtime_error("Parser error at line " + std::to_string(peek().line) +
                                         ": Expected a package, import, choice, class or fn declaration (got: " + peek().text + ")");
            }
        }

        return file;
    }

private:
    std::vector<CarbonToken> tokens_;
    size_t pos_;
    int parseNesting_ = 0;
    int blockNesting_ = 0;

    bool isAtEnd() const {
        return pos_ >= tokens_.size() || tokens_[pos_].type == CarbonTokenType::END_OF_FILE;
    }

    const CarbonToken& peek() const { return tokens_[pos_]; }
    const CarbonToken& previous() const { return tokens_[pos_ - 1]; }
    bool check(CarbonTokenType type) const { return !isAtEnd() && peek().type == type; }

    const CarbonToken& advance() {
        if (!isAtEnd()) pos_++;
        return previous();
    }

    bool match(CarbonTokenType type) {
        if (check(type)) {
            advance();
            return true;
        }
        return false;
    }

    const CarbonToken& consume(CarbonTokenType type, const std::string& err) {
        if (check(type)) return advance();
        throw std::runtime_error("Parser error at line " + std::to_string(peek().line) + ": " + err + " (got: " + peek().text + ")");
    }

    std::shared_ptr<PackageDecl> parsePackage() {
        consume(CarbonTokenType::PACKAGE, "Expected 'package'");
        std::string name;
        while (!isAtEnd() && !check(CarbonTokenType::API) && !check(CarbonTokenType::IMPL) && !check(CarbonTokenType::SEMICOLON)) {
            name += advance().text;
        }
        std::string role = "api";
        if (match(CarbonTokenType::API)) role = "api";
        else if (match(CarbonTokenType::IMPL)) role = "impl";
        consume(CarbonTokenType::SEMICOLON, "Expected ';' after package declaration");
        auto pkg = std::make_shared<PackageDecl>();
        pkg->name = name;
        pkg->role = role;
        return pkg;
    }

    std::shared_ptr<ImportDecl> parseImport() {
        consume(CarbonTokenType::IMPORT, "Expected 'import'");
        std::string kind = "Carbon";
        if (match(CarbonTokenType::CPP)) {
            kind = "Cpp";
        }
        if (match(CarbonTokenType::LIBRARY)) {
            // e.g. library "polyglot_bridge.h"
        }
        std::string lib = "";
        if (check(CarbonTokenType::STRING_LITERAL)) {
            lib = advance().text;
        }
        consume(CarbonTokenType::SEMICOLON, "Expected ';' after import");
        auto imp = std::make_shared<ImportDecl>();
        imp->kind = kind;
        imp->libraryPath = lib;
        return imp;
    }

    std::shared_ptr<ChoiceDecl> parseChoice() {
        consume(CarbonTokenType::CHOICE, "Expected 'choice'");
        std::string name = consume(CarbonTokenType::IDENTIFIER, "Expected choice name").text;
        consume(CarbonTokenType::LBRACE, "Expected '{'");
        auto choice = std::make_shared<ChoiceDecl>();
        choice->name = name;
        while (!check(CarbonTokenType::RBRACE) && !isAtEnd()) {
            std::string variant = consume(CarbonTokenType::IDENTIFIER, "Expected variant name").text;
            if (match(CarbonTokenType::LPAREN)) {
                variant += "(";
                while (!check(CarbonTokenType::RPAREN) && !isAtEnd()) {
                    variant += advance().text;
                }
                consume(CarbonTokenType::RPAREN, "Expected ')'");
                variant += ")";
            }
            choice->variants.push_back(variant);
            match(CarbonTokenType::COMMA);
        }
        consume(CarbonTokenType::RBRACE, "Expected '}'");
        return choice;
    }

    void skipClass() {
        consume(CarbonTokenType::CLASS, "Expected 'class'");
        while (!check(CarbonTokenType::LBRACE) && !isAtEnd()) advance();
        if (match(CarbonTokenType::LBRACE)) {
            int depth = 1;
            while (depth > 0 && !isAtEnd()) {
                if (check(CarbonTokenType::LBRACE)) depth++;
                else if (check(CarbonTokenType::RBRACE)) depth--;
                advance();
            }
        }
    }

    std::shared_ptr<FunctionDecl> parseFunction() {
        consume(CarbonTokenType::FN, "Expected 'fn'");
        std::string name = consume(CarbonTokenType::IDENTIFIER, "Expected function name").text;
        consume(CarbonTokenType::LPAREN, "Expected '('");

        auto fn = std::make_shared<FunctionDecl>();
        fn->name = name;

        while (!check(CarbonTokenType::RPAREN) && !isAtEnd()) {
            std::string pName = consume(CarbonTokenType::IDENTIFIER, "Expected param name").text;
            consume(CarbonTokenType::COLON, "Expected ':'");
            std::string pType = parseTypeString();
            fn->params.push_back({pName, pType, -1});
            if (!check(CarbonTokenType::RPAREN)) {
                consume(CarbonTokenType::COMMA, "Expected ','");
            }
        }
        consume(CarbonTokenType::RPAREN, "Expected ')'");

        fn->returnType = "void";
        if (match(CarbonTokenType::ARROW)) {
            fn->returnType = parseTypeString();
        }

        consume(CarbonTokenType::LBRACE, "Expected '{'");
        while (!check(CarbonTokenType::RBRACE) && !isAtEnd()) {
            fn->body.push_back(parseStatement());
        }
        consume(CarbonTokenType::RBRACE, "Expected '}'");

        return fn;
    }

    std::string parseTypeString() {
        std::string typeStr;
        if (match(CarbonTokenType::LBRACKET)) {
            typeStr = "[";
            while (!check(CarbonTokenType::RBRACKET) && !isAtEnd()) {
                typeStr += advance().text;
            }
            consume(CarbonTokenType::RBRACKET, "Expected ']'");
            typeStr += "]";
            return typeStr;
        }
        typeStr = advance().text;
        return typeStr;
    }

    std::shared_ptr<CarbonStmt> parseStatement() {
        if (check(CarbonTokenType::VAR) || check(CarbonTokenType::LET)) {
            return parseVarDecl();
        }
        if (check(CarbonTokenType::RETURN)) {
            return parseReturn();
        }
        if (check(CarbonTokenType::IF)) {
            return parseIf();
        }
        if (check(CarbonTokenType::WHILE)) {
            return parseWhile();
        }

        // Assignment or ExprStmt
        if (check(CarbonTokenType::IDENTIFIER)) {
            size_t nextPos = pos_ + 1;
            if (nextPos < tokens_.size()) {
                CarbonTokenType nType = tokens_[nextPos].type;
                if (nType == CarbonTokenType::ASSIGN || nType == CarbonTokenType::PLUS_ASSIGN || nType == CarbonTokenType::MINUS_ASSIGN) {
                    std::string target = advance().text;
                    std::string op = advance().text;
                    auto expr = parseExpression();
                    consume(CarbonTokenType::SEMICOLON, "Expected ';' after assignment");
                    auto assign = std::make_shared<AssignStmt>();
                    assign->target = target;
                    assign->op = op;
                    assign->expr = expr;
                    return assign;
                }
            }
        }

        auto expr = parseExpression();
        consume(CarbonTokenType::SEMICOLON, "Expected ';' after expression");
        auto stmt = std::make_shared<ExprStmt>();
        stmt->expr = expr;
        return stmt;
    }

    std::shared_ptr<CarbonStmt> parseVarDecl() {
        bool isVar = match(CarbonTokenType::VAR);
        if (!isVar) consume(CarbonTokenType::LET, "Expected 'var' or 'let'");

        std::string name = consume(CarbonTokenType::IDENTIFIER, "Expected variable name").text;
        consume(CarbonTokenType::COLON, "Expected ':'");
        std::string typeStr = parseTypeString();

        std::shared_ptr<CarbonExpr> init = nullptr;
        if (match(CarbonTokenType::ASSIGN)) {
            init = parseExpression();
        }
        consume(CarbonTokenType::SEMICOLON, "Expected ';' after declaration");

        auto decl = std::make_shared<VariableDeclStmt>();
        decl->isVar = isVar;
        decl->name = name;
        decl->typeAnnotation = typeStr;
        decl->init = init;
        return decl;
    }

    std::shared_ptr<CarbonStmt> parseReturn() {
        consume(CarbonTokenType::RETURN, "Expected 'return'");
        std::shared_ptr<CarbonExpr> expr = nullptr;
        if (!check(CarbonTokenType::SEMICOLON)) {
            expr = parseExpression();
        }
        consume(CarbonTokenType::SEMICOLON, "Expected ';' after return");
        auto ret = std::make_shared<ReturnStmt>();
        ret->expr = expr;
        return ret;
    }

    std::shared_ptr<CarbonStmt> parseIf() {
        NestingGuard guard(blockNesting_, kMaxBlockNesting, "block");
        consume(CarbonTokenType::IF, "Expected 'if'");
        consume(CarbonTokenType::LPAREN, "Expected '('");
        auto cond = parseExpression();
        consume(CarbonTokenType::RPAREN, "Expected ')'");

        consume(CarbonTokenType::LBRACE, "Expected '{'");
        std::vector<std::shared_ptr<CarbonStmt>> thenBranch;
        while (!check(CarbonTokenType::RBRACE) && !isAtEnd()) {
            thenBranch.push_back(parseStatement());
        }
        consume(CarbonTokenType::RBRACE, "Expected '}'");

        std::vector<std::shared_ptr<CarbonStmt>> elseBranch;
        if (match(CarbonTokenType::ELSE)) {
            if (check(CarbonTokenType::IF)) {
                elseBranch.push_back(parseIf());
            } else {
                consume(CarbonTokenType::LBRACE, "Expected '{'");
                while (!check(CarbonTokenType::RBRACE) && !isAtEnd()) {
                    elseBranch.push_back(parseStatement());
                }
                consume(CarbonTokenType::RBRACE, "Expected '}'");
            }
        }

        auto ifStmt = std::make_shared<IfStmt>();
        ifStmt->condition = cond;
        ifStmt->thenBranch = thenBranch;
        ifStmt->elseBranch = elseBranch;
        return ifStmt;
    }

    std::shared_ptr<CarbonStmt> parseWhile() {
        NestingGuard guard(blockNesting_, kMaxBlockNesting, "block");
        consume(CarbonTokenType::WHILE, "Expected 'while'");
        consume(CarbonTokenType::LPAREN, "Expected '('");
        auto cond = parseExpression();
        consume(CarbonTokenType::RPAREN, "Expected ')'");

        consume(CarbonTokenType::LBRACE, "Expected '{'");
        std::vector<std::shared_ptr<CarbonStmt>> body;
        while (!check(CarbonTokenType::RBRACE) && !isAtEnd()) {
            body.push_back(parseStatement());
        }
        consume(CarbonTokenType::RBRACE, "Expected '}'");

        auto whileStmt = std::make_shared<WhileStmt>();
        whileStmt->condition = cond;
        whileStmt->body = body;
        return whileStmt;
    }

    // Expression parsing with precedence climbing
    struct NestingGuard {
        int& depth;
        NestingGuard(int& d, int limit, const char* what) : depth(d) {
            if (++depth > limit) {
                --depth;
                throw std::runtime_error(std::string("Maximum ") + what + " nesting depth exceeded");
            }
        }
        ~NestingGuard() { --depth; }
    };

    static std::shared_ptr<CarbonExpr> makeBinary(const std::string& op, std::shared_ptr<CarbonExpr> left,
                                                  std::shared_ptr<CarbonExpr> right) {
        auto bin = std::make_shared<BinaryExpr>();
        bin->depth = 1 + std::max(left->depth, right->depth);
        if (bin->depth > kMaxExprDepth) {
            throw std::runtime_error("Maximum expression depth exceeded (" + std::to_string(kMaxExprDepth) + ")");
        }
        bin->op = op;
        bin->left = std::move(left);
        bin->right = std::move(right);
        return bin;
    }

    std::shared_ptr<CarbonExpr> parseExpression() {
        NestingGuard guard(parseNesting_, kMaxParseNesting, "expression");
        return parseLogicalOr();
    }

    std::shared_ptr<CarbonExpr> parseLogicalOr() {
        auto expr = parseLogicalAnd();
        while (match(CarbonTokenType::LOGICAL_OR)) {
            std::string op = previous().text;
            auto right = parseLogicalAnd();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseLogicalAnd() {
        auto expr = parseEquality();
        while (match(CarbonTokenType::LOGICAL_AND)) {
            std::string op = previous().text;
            auto right = parseEquality();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseEquality() {
        auto expr = parseComparison();
        while (match(CarbonTokenType::EQ) || match(CarbonTokenType::NEQ)) {
            std::string op = previous().text;
            auto right = parseComparison();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseComparison() {
        auto expr = parseBitwise();
        while (match(CarbonTokenType::LT) || match(CarbonTokenType::LTE) ||
               match(CarbonTokenType::GT) || match(CarbonTokenType::GTE)) {
            std::string op = previous().text;
            auto right = parseBitwise();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseBitwise() {
        auto expr = parseAdditive();
        while (match(CarbonTokenType::BIT_AND) || match(CarbonTokenType::BIT_OR) ||
               match(CarbonTokenType::BIT_XOR) || match(CarbonTokenType::BIT_SHL) ||
               match(CarbonTokenType::BIT_SHR)) {
            std::string op = previous().text;
            auto right = parseAdditive();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseAdditive() {
        auto expr = parseMultiplicative();
        while (match(CarbonTokenType::PLUS) || match(CarbonTokenType::MINUS)) {
            std::string op = previous().text;
            auto right = parseMultiplicative();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseMultiplicative() {
        auto expr = parseCast();
        while (match(CarbonTokenType::STAR) || match(CarbonTokenType::SLASH) || match(CarbonTokenType::PERCENT)) {
            std::string op = previous().text;
            auto right = parseCast();
            expr = makeBinary(op, expr, right);
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseCast() {
        auto expr = parseUnary();
        while (match(CarbonTokenType::AS)) {
            std::string targetType = advance().text;
            auto cast = std::make_shared<CastExpr>();
            cast->depth = expr->depth + 1;
            if (cast->depth > kMaxExprDepth) throw std::runtime_error("Maximum expression depth exceeded");
            cast->expr = expr;
            cast->targetType = targetType;
            expr = cast;
        }
        return expr;
    }

    std::shared_ptr<CarbonExpr> parseUnary() {
        if (!check(CarbonTokenType::MINUS) && !check(CarbonTokenType::LOGICAL_NOT)) return parsePrimary();
        NestingGuard guard(parseNesting_, kMaxParseNesting, "expression");
        const char op = advance().text[0];
        if (op == '-' && check(CarbonTokenType::NUMBER_INT)) {
            // Folded, so that the smallest i64 can be written down.
            auto lit = std::make_shared<LiteralExpr>();
            lit->value = "-" + advance().text;
            lit->isInt = true;
            return lit;
        }
        auto unary = std::make_shared<UnaryExpr>();
        unary->op = op;
        unary->operand = parseUnary();
        unary->depth = unary->operand->depth + 1;
        if (unary->depth > kMaxExprDepth) throw std::runtime_error("Maximum expression depth exceeded");
        return unary;
    }

    std::shared_ptr<CarbonExpr> parsePrimary() {
        if (match(CarbonTokenType::NUMBER_INT)) {
            auto lit = std::make_shared<LiteralExpr>();
            lit->value = previous().text;
            lit->isInt = true; lit->isFloat = false; lit->isBool = false; lit->isString = false;
            return lit;
        }
        if (match(CarbonTokenType::NUMBER_FLOAT)) {
            auto lit = std::make_shared<LiteralExpr>();
            lit->value = previous().text;
            lit->isFloat = true; lit->isInt = false; lit->isBool = false; lit->isString = false;
            return lit;
        }
        if (match(CarbonTokenType::STRING_LITERAL)) {
            auto lit = std::make_shared<LiteralExpr>();
            lit->value = previous().text;
            lit->isString = true; lit->isInt = false; lit->isFloat = false; lit->isBool = false;
            return lit;
        }
        if (match(CarbonTokenType::BOOLEAN_LITERAL)) {
            auto lit = std::make_shared<LiteralExpr>();
            lit->value = previous().text;
            lit->isBool = true; lit->isInt = false; lit->isFloat = false; lit->isString = false;
            return lit;
        }

        // Cpp interop call: Cpp.FunctionName(...)
        if (check(CarbonTokenType::CPP)) {
            advance(); // consume Cpp
            consume(CarbonTokenType::DOT, "Expected '.' after Cpp");
            std::string fn = consume(CarbonTokenType::IDENTIFIER, "Expected C++ function name").text;
            consume(CarbonTokenType::LPAREN, "Expected '('");
            auto cppCall = std::make_shared<CppCallExpr>();
            cppCall->functionName = fn;
            while (!check(CarbonTokenType::RPAREN) && !isAtEnd()) {
                cppCall->args.push_back(parseExpression());
                if (!check(CarbonTokenType::RPAREN)) consume(CarbonTokenType::COMMA, "Expected ','");
            }
            consume(CarbonTokenType::RPAREN, "Expected ')'");
            for (const auto& a : cppCall->args) cppCall->depth = std::max(cppCall->depth, a->depth + 1);
            return cppCall;
        }

        // Function call or Identifier
        if (match(CarbonTokenType::IDENTIFIER)) {
            std::string name = previous().text;
            if (match(CarbonTokenType::LPAREN)) {
                auto call = std::make_shared<CallExpr>();
                call->callee = name;
                while (!check(CarbonTokenType::RPAREN) && !isAtEnd()) {
                    call->args.push_back(parseExpression());
                    if (!check(CarbonTokenType::RPAREN)) consume(CarbonTokenType::COMMA, "Expected ','");
                }
                consume(CarbonTokenType::RPAREN, "Expected ')'");
                for (const auto& a : call->args) call->depth = std::max(call->depth, a->depth + 1);
                return call;
            }
            auto id = std::make_shared<IdentifierExpr>();
            id->name = name;
            return id;
        }

        if (match(CarbonTokenType::LPAREN)) {
            auto expr = parseExpression();
            consume(CarbonTokenType::RPAREN, "Expected ')'");
            return expr;
        }

        throw std::runtime_error("Unexpected token in expression: " + peek().text + " at line " + std::to_string(peek().line));
    }
};

#endif // CARBON_PARSER_HPP
