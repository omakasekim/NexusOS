#ifndef CARBON_LEXER_HPP
#define CARBON_LEXER_HPP

#include <string>
#include <vector>
#include <cctype>
#include <unordered_map>
#include <sstream>

enum class CarbonTokenType {
    // Keywords
    PACKAGE,
    LIBRARY,
    API,
    IMPL,
    IMPORT,
    CPP,
    FN,
    VAR,
    LET,
    RETURN,
    IF,
    ELSE,
    WHILE,
    CLASS,
    CHOICE,
    INTERFACE,
    AS,

    // Types
    TYPE_I32,
    TYPE_I64,
    TYPE_U32,
    TYPE_U64,
    TYPE_F32,
    TYPE_F64,
    TYPE_BOOL,
    TYPE_STRING,

    // Literals
    IDENTIFIER,
    NUMBER_INT,
    NUMBER_FLOAT,
    STRING_LITERAL,
    BOOLEAN_LITERAL,

    // Operators & Delimiters
    PLUS, MINUS, STAR, SLASH, PERCENT,
    ASSIGN, PLUS_ASSIGN, MINUS_ASSIGN,
    EQ, NEQ, LT, LTE, GT, GTE,
    LOGICAL_AND, LOGICAL_OR, LOGICAL_NOT,
    BIT_AND, BIT_OR, BIT_XOR, BIT_SHL, BIT_SHR,
    ARROW,      // ->
    COLON,      // :
    SEMICOLON,  // ;
    COMMA,      // ,
    DOT,        // .
    LPAREN, RPAREN,   // ( )
    LBRACE, RBRACE,   // { }
    LBRACKET, RBRACKET, // [ ]

    END_OF_FILE,
    UNKNOWN
};

struct CarbonToken {
    CarbonTokenType type;
    std::string text;
    int line;
    int column;
};

class CarbonLexer {
public:
    explicit CarbonLexer(std::string source) : source_(std::move(source)), pos_(0), line_(1), col_(1) {
        initKeywords();
    }

    std::vector<CarbonToken> Tokenize() {
        std::vector<CarbonToken> tokens;
        while (!isAtEnd()) {
            skipWhitespaceAndComments();
            if (isAtEnd()) break;

            char c = peek();
            int startCol = col_;
            int startLine = line_;

            if (std::isalpha(c) || c == '_') {
                tokens.push_back(lexIdentifierOrKeyword());
            } else if (std::isdigit(c)) {
                tokens.push_back(lexNumber());
            } else if (c == '"') {
                tokens.push_back(lexString());
            } else {
                tokens.push_back(lexOperatorOrDelimiter());
            }
        }
        tokens.push_back({CarbonTokenType::END_OF_FILE, "", line_, col_});
        return tokens;
    }

private:
    std::string source_;
    size_t pos_;
    int line_;
    int col_;
    std::unordered_map<std::string, CarbonTokenType> keywords_;

    void initKeywords() {
        keywords_["package"] = CarbonTokenType::PACKAGE;
        keywords_["library"] = CarbonTokenType::LIBRARY;
        keywords_["api"] = CarbonTokenType::API;
        keywords_["impl"] = CarbonTokenType::IMPL;
        keywords_["import"] = CarbonTokenType::IMPORT;
        keywords_["Cpp"] = CarbonTokenType::CPP;
        keywords_["fn"] = CarbonTokenType::FN;
        keywords_["var"] = CarbonTokenType::VAR;
        keywords_["let"] = CarbonTokenType::LET;
        keywords_["return"] = CarbonTokenType::RETURN;
        keywords_["if"] = CarbonTokenType::IF;
        keywords_["else"] = CarbonTokenType::ELSE;
        keywords_["while"] = CarbonTokenType::WHILE;
        keywords_["class"] = CarbonTokenType::CLASS;
        keywords_["choice"] = CarbonTokenType::CHOICE;
        keywords_["interface"] = CarbonTokenType::INTERFACE;
        keywords_["as"] = CarbonTokenType::AS;
        keywords_["true"] = CarbonTokenType::BOOLEAN_LITERAL;
        keywords_["false"] = CarbonTokenType::BOOLEAN_LITERAL;

        keywords_["i32"] = CarbonTokenType::TYPE_I32;
        keywords_["i64"] = CarbonTokenType::TYPE_I64;
        keywords_["u32"] = CarbonTokenType::TYPE_U32;
        keywords_["u64"] = CarbonTokenType::TYPE_U64;
        keywords_["f32"] = CarbonTokenType::TYPE_F32;
        keywords_["f64"] = CarbonTokenType::TYPE_F64;
        keywords_["bool"] = CarbonTokenType::TYPE_BOOL;
        keywords_["String"] = CarbonTokenType::TYPE_STRING;
    }

    bool isAtEnd() const { return pos_ >= source_.size(); }
    char peek() const { return isAtEnd() ? '\0' : source_[pos_]; }
    char peekNext() const { return (pos_ + 1 >= source_.size()) ? '\0' : source_[pos_ + 1]; }
    char advance() {
        char c = source_[pos_++];
        if (c == '\n') {
            line_++;
            col_ = 1;
        } else {
            col_++;
        }
        return c;
    }

    void skipWhitespaceAndComments() {
        while (!isAtEnd()) {
            char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
            } else if (c == '/' && peekNext() == '/') {
                // Single line comment
                while (!isAtEnd() && peek() != '\n') {
                    advance();
                }
            } else if (c == '/' && peekNext() == '*') {
                // Multi-line comment
                advance(); advance();
                while (!isAtEnd() && !(peek() == '*' && peekNext() == '/')) {
                    advance();
                }
                if (!isAtEnd()) { advance(); advance(); }
            } else {
                break;
            }
        }
    }

    CarbonToken lexIdentifierOrKeyword() {
        int startLine = line_;
        int startCol = col_;
        std::string text;
        while (!isAtEnd() && (std::isalnum(peek()) || peek() == '_')) {
            text += advance();
        }
        auto it = keywords_.find(text);
        if (it != keywords_.end()) {
            return {it->second, text, startLine, startCol};
        }
        return {CarbonTokenType::IDENTIFIER, text, startLine, startCol};
    }

    CarbonToken lexNumber() {
        int startLine = line_;
        int startCol = col_;
        std::string text;
        bool isFloat = false;
        while (!isAtEnd() && std::isdigit(peek())) {
            text += advance();
        }
        if (!isAtEnd() && peek() == '.' && std::isdigit(peekNext())) {
            isFloat = true;
            text += advance(); // consume '.'
            while (!isAtEnd() && std::isdigit(peek())) {
                text += advance();
            }
        }
        return {isFloat ? CarbonTokenType::NUMBER_FLOAT : CarbonTokenType::NUMBER_INT, text, startLine, startCol};
    }

    CarbonToken lexString() {
        int startLine = line_;
        int startCol = col_;
        advance(); // consume opening "
        std::string text;
        while (!isAtEnd() && peek() != '"') {
            if (peek() == '\\') {
                advance();
                if (!isAtEnd()) text += advance();
            } else {
                text += advance();
            }
        }
        if (!isAtEnd()) advance(); // consume closing "
        return {CarbonTokenType::STRING_LITERAL, text, startLine, startCol};
    }

    CarbonToken lexOperatorOrDelimiter() {
        int startLine = line_;
        int startCol = col_;
        char c = advance();

        switch (c) {
            case '+':
                if (peek() == '=') { advance(); return {CarbonTokenType::PLUS_ASSIGN, "+=", startLine, startCol}; }
                return {CarbonTokenType::PLUS, "+", startLine, startCol};
            case '-':
                if (peek() == '>') { advance(); return {CarbonTokenType::ARROW, "->", startLine, startCol}; }
                if (peek() == '=') { advance(); return {CarbonTokenType::MINUS_ASSIGN, "-=", startLine, startCol}; }
                return {CarbonTokenType::MINUS, "-", startLine, startCol};
            case '*': return {CarbonTokenType::STAR, "*", startLine, startCol};
            case '/': return {CarbonTokenType::SLASH, "/", startLine, startCol};
            case '%': return {CarbonTokenType::PERCENT, "%", startLine, startCol};
            case '=':
                if (peek() == '=') { advance(); return {CarbonTokenType::EQ, "==", startLine, startCol}; }
                return {CarbonTokenType::ASSIGN, "=", startLine, startCol};
            case '!':
                if (peek() == '=') { advance(); return {CarbonTokenType::NEQ, "!=", startLine, startCol}; }
                return {CarbonTokenType::LOGICAL_NOT, "!", startLine, startCol};
            case '<':
                if (peek() == '<') { advance(); return {CarbonTokenType::BIT_SHL, "<<", startLine, startCol}; }
                if (peek() == '=') { advance(); return {CarbonTokenType::LTE, "<=", startLine, startCol}; }
                return {CarbonTokenType::LT, "<", startLine, startCol};
            case '>':
                if (peek() == '>') { advance(); return {CarbonTokenType::BIT_SHR, ">>", startLine, startCol}; }
                if (peek() == '=') { advance(); return {CarbonTokenType::GTE, ">=", startLine, startCol}; }
                return {CarbonTokenType::GT, ">", startLine, startCol};
            case '&':
                if (peek() == '&') { advance(); return {CarbonTokenType::LOGICAL_AND, "&&", startLine, startCol}; }
                return {CarbonTokenType::BIT_AND, "&", startLine, startCol};
            case '|':
                if (peek() == '|') { advance(); return {CarbonTokenType::LOGICAL_OR, "||", startLine, startCol}; }
                return {CarbonTokenType::BIT_OR, "|", startLine, startCol};
            case '^': return {CarbonTokenType::BIT_XOR, "^", startLine, startCol};
            case ':': return {CarbonTokenType::COLON, ":", startLine, startCol};
            case ';': return {CarbonTokenType::SEMICOLON, ";", startLine, startCol};
            case ',': return {CarbonTokenType::COMMA, ",", startLine, startCol};
            case '.': return {CarbonTokenType::DOT, ".", startLine, startCol};
            case '(': return {CarbonTokenType::LPAREN, "(", startLine, startCol};
            case ')': return {CarbonTokenType::RPAREN, ")", startLine, startCol};
            case '{': return {CarbonTokenType::LBRACE, "{", startLine, startCol};
            case '}': return {CarbonTokenType::RBRACE, "}", startLine, startCol};
            case '[': return {CarbonTokenType::LBRACKET, "[", startLine, startCol};
            case ']': return {CarbonTokenType::RBRACKET, "]", startLine, startCol};
            default: return {CarbonTokenType::UNKNOWN, std::string(1, c), startLine, startCol};
        }
    }
};

#endif // CARBON_LEXER_HPP
