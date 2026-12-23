#ifndef CARBON_LEXER_HPP
#define CARBON_LEXER_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <unordered_map>
#include <sstream>
#include <stdexcept>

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

            if (isWordStart(c)) {
                tokens.push_back(lexIdentifierOrKeyword());
            } else if (isDigit(c)) {
                tokens.push_back(lexNumber());
            } else if (c == '"') {
                tokens.push_back(lexString());
            } else if (c == '\'') {
                tokens.push_back(lexCharacter());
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
        keywords_["and"] = CarbonTokenType::LOGICAL_AND;
        keywords_["or"] = CarbonTokenType::LOGICAL_OR;
        keywords_["not"] = CarbonTokenType::LOGICAL_NOT;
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

    // Plain ASCII tests: the <cctype> functions are undefined for bytes >= 0x80.
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    static bool isWordStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
    static bool isWord(char c) { return isWordStart(c) || isDigit(c); }

    [[noreturn]] static void fail(const std::string& msg, int line, int col) {
        throw std::runtime_error("Lexer error at line " + std::to_string(line) + ", column " + std::to_string(col) + ": " + msg);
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
                const int startLine = line_, startCol = col_;
                advance(); advance();
                while (!isAtEnd() && !(peek() == '*' && peekNext() == '/')) {
                    advance();
                }
                if (isAtEnd()) fail("Unterminated comment", startLine, startCol);
                advance(); advance();
            } else {
                break;
            }
        }
    }

    CarbonToken lexIdentifierOrKeyword() {
        int startLine = line_;
        int startCol = col_;
        std::string text;
        while (!isAtEnd() && isWord(peek())) {
            text += advance();
        }
        auto it = keywords_.find(text);
        if (it != keywords_.end()) {
            // The word operators share the spelling of their symbols from here on.
            if (it->second == CarbonTokenType::LOGICAL_AND) text = "&&";
            else if (it->second == CarbonTokenType::LOGICAL_OR) text = "||";
            else if (it->second == CarbonTokenType::LOGICAL_NOT) text = "!";
            return {it->second, text, startLine, startCol};
        }
        return {CarbonTokenType::IDENTIFIER, text, startLine, startCol};
    }

    // Decimal, 0x and 0b integers and decimal floats, with '_' between digits.
    // Integer tokens carry their value in decimal.
    CarbonToken lexNumber() {
        const int startLine = line_;
        const int startCol = col_;
        std::string raw;
        bool isFloat = false;
        const bool radixPrefix = peek() == '0' && (peekNext() == 'x' || peekNext() == 'b');
        while (!isAtEnd()) {
            if (isWord(peek())) {
                const char c = advance();
                if (c != '_') raw += c;
                if (!radixPrefix && c == 'e' && (peek() == '+' || peek() == '-')) raw += advance();
            } else if (!radixPrefix && !isFloat && peek() == '.' && isDigit(peekNext())) {
                isFloat = true;
                raw += advance();
            } else {
                break;
            }
        }
        if (radixPrefix) {
            const uint64_t base = raw[1] == 'x' ? 16 : 2;
            uint64_t value = 0;
            if (raw.size() == 2) fail("Number '" + raw + "' has no digits", startLine, startCol);
            for (size_t i = 2; i < raw.size(); ++i) {
                const char c = raw[i];
                uint64_t digit = 99;
                if (isDigit(c)) digit = static_cast<uint64_t>(c - '0');
                else if (c >= 'A' && c <= 'F') digit = static_cast<uint64_t>(c - 'A') + 10;
                else if (c >= 'a' && c <= 'f') digit = static_cast<uint64_t>(c - 'a') + 10;
                if (digit >= base) fail("Invalid number '" + raw + "'", startLine, startCol);
                if (value > (UINT64_MAX - digit) / base) fail("Number '" + raw + "' is too large for 64 bits", startLine, startCol);
                value = value * base + digit;
            }
            return {CarbonTokenType::NUMBER_INT, std::to_string(value), startLine, startCol};
        }
        // digits [. digits] [e [+-] digits]
        size_t i = 0;
        const auto digits = [&] { const size_t from = i; while (i < raw.size() && isDigit(raw[i])) ++i; return i > from; };
        bool ok = digits();
        if (i < raw.size() && raw[i] == '.') { ++i; ok = digits() && ok; }
        if (i < raw.size() && raw[i] == 'e') {
            isFloat = true;
            ++i;
            if (i < raw.size() && (raw[i] == '+' || raw[i] == '-')) ++i;
            ok = digits() && ok;
        }
        if (!ok || i != raw.size()) fail("Invalid number '" + raw + "'", startLine, startCol);
        return {isFloat ? CarbonTokenType::NUMBER_FLOAT : CarbonTokenType::NUMBER_INT, raw, startLine, startCol};
    }

    char lexEscape(int line, int col) {
        advance(); // consume the backslash
        if (isAtEnd()) fail("Unterminated escape sequence", line, col);
        const char c = advance();
        switch (c) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case '0': return '\0';
            case '\\': case '"': case '\'': return c;
            default: fail(std::string("Unknown escape sequence '\\") + c + "'", line, col);
        }
    }

    CarbonToken lexString() {
        const int startLine = line_;
        const int startCol = col_;
        advance(); // consume opening "
        std::string text;
        while (!isAtEnd() && peek() != '"' && peek() != '\n') {
            text += peek() == '\\' ? lexEscape(line_, col_) : advance();
        }
        if (isAtEnd() || peek() != '"') fail("Unterminated string", startLine, startCol);
        advance(); // consume closing "
        return {CarbonTokenType::STRING_LITERAL, text, startLine, startCol};
    }

    // 'c' is an integer literal holding the character code.
    CarbonToken lexCharacter() {
        const int startLine = line_;
        const int startCol = col_;
        advance(); // consume opening '
        if (isAtEnd() || peek() == '\'' || peek() == '\n') fail("Empty character literal", startLine, startCol);
        const char c = peek() == '\\' ? lexEscape(line_, col_) : advance();
        if (static_cast<unsigned char>(c) >= 0x80) fail("Character literals must be ASCII", startLine, startCol);
        if (isAtEnd() || peek() != '\'') fail("Unterminated character literal", startLine, startCol);
        advance(); // consume closing '
        return {CarbonTokenType::NUMBER_INT, std::to_string(static_cast<int>(c)), startLine, startCol};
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
            default: break;
        }
        if (static_cast<unsigned char>(c) >= 0x80) fail("Only ASCII is allowed outside strings and comments", startLine, startCol);
        fail(std::string("Unexpected character '") + c + "'", startLine, startCol);
    }
};

#endif // CARBON_LEXER_HPP
