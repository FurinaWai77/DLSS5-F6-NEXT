#pragma once

#include "GimiPlan.h"
#include "GimiCompileDiagnostic.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <utility>

namespace gimi::detail
{
// Pure language parsing. Operand resolution belongs to the caller; this module
// has no device, runtime, resource ownership or execution dependencies.
struct Operator { std::string_view token; int precedence; ExprOp op; bool right = false; };
// Versioned language table, deliberately independent of ORFix's character data.
inline constexpr Operator Operators[] = {
    {"||", 1, ExprOp::Or}, {"&&", 2, ExprOp::And},
    {"|", 3, ExprOp::BitOr}, {"^", 4, ExprOp::BitXor}, {"&", 5, ExprOp::BitAnd},
    {"===", 6, ExprOp::Identical}, {"!==", 6, ExprOp::NotIdentical}, {"==", 6, ExprOp::Equal}, {"!=", 6, ExprOp::NotEqual},
    {"<=", 7, ExprOp::LessEqual}, {">=", 7, ExprOp::GreaterEqual}, {"<", 7, ExprOp::Less}, {">", 7, ExprOp::Greater},
    {"<<", 8, ExprOp::ShiftLeft}, {">>", 8, ExprOp::ShiftRight},
    {"+", 9, ExprOp::Add}, {"-", 9, ExprOp::Subtract}, {"**", 11, ExprOp::Power, true},
    {"//", 10, ExprOp::FloorDivide}, {"*", 10, ExprOp::Multiply}, {"/", 10, ExprOp::Divide}, {"%", 10, ExprOp::Modulo}};

class ExpressionParser
{
    std::string text_;
    std::size_t pos_ = 0;
    SourceLocation source_;
    std::function<ExprToken(std::string_view)> operand_;
    std::function<ExprToken(Target, Target, bool)> identityTest_;
    std::vector<ExprToken> code_;
    std::uint32_t depth_ = 0, maxDepth_;

    void Space() { while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) ++pos_; }
    void Atom()
    {
        Space();
        if (pos_ == text_.size()) Fail(source_, "Missing expression operand", DiagnosticCode::InvalidSyntax);
        const char c = text_[pos_];
        if (c == '+' || c == '-' || c == '!')
        {
            ++pos_;
            Parse(12); // upstream unary binds more tightly than exponent
            code_.push_back({c == '+' ? ExprOp::Positive : c == '-' ? ExprOp::Negate : ExprOp::Not});
            return;
        }
        if (c == '(')
        {
            ++pos_; Parse(1); Space();
            if (pos_ == text_.size() || text_[pos_++] != ')') Fail(source_, "Unclosed expression parenthesis", DiagnosticCode::InvalidSyntax);
            return;
        }
        if ((c >= '0' && c <= '9') || c == '.')
        {
            // Float parsing intentionally treats leading zeros as decimal (ORFix
            // uses 037731.17). Locale-independent decimal/scientific literals.
            float value = 0;
            const auto parsed = std::from_chars(text_.data() + pos_, text_.data() + text_.size(), value, std::chars_format::general);
            if (parsed.ec != std::errc() || parsed.ptr == text_.data() + pos_ || !std::isfinite(value))
                Fail(source_, "Invalid/nonfinite numeric literal");
            pos_ = static_cast<std::size_t>(parsed.ptr - text_.data());
            code_.push_back({ExprOp::Literal, value});
            return;
        }
        const auto start = pos_;
        const bool identity = c == '@';
        if (identity) ++pos_;
        const auto name = pos_;
        while (pos_ < text_.size())
        {
            const auto x = text_[pos_];
            if ((x >= 'a' && x <= 'z') || (x >= '0' && x <= '9') || x == '_' || x == '$' || x == '\\' || x == '.') ++pos_;
            else if (x == '-' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '>') pos_ += 2;
            else if (x == '-' && pos_ == name + 2 && pos_ + 1 < text_.size() &&
                     (((identity ? text_.compare(pos_ + 1, 2, "cb") == 0 : text_[pos_ + 1] == 't') &&
                       (text_.compare(name, 2, "ps") == 0 || text_.compare(name, 2, "vs") == 0)) ||
                      (!identity && (text_[pos_ + 1] == 't' || text_[pos_ + 1] == 'u') && text_.compare(name, 2, "cs") == 0))) ++pos_;
            // A package-relative namespace may contain a hyphen in a filename;
            // only consume it inside the namespace portion, before a '\\'.
            else if (x == '-' && text_.find('\\', start) < pos_ &&
                     text_.find('\\', pos_ + 1) < text_.find_first_of(" \t()!<>=+*/%&|,$", pos_ + 1)) ++pos_;
            else break;
        }
        if (name == pos_) Fail(source_, "Unsupported expression token at column " + std::to_string(start + 1));
        code_.push_back(operand_(std::string_view(text_).substr(start, pos_ - start)));
    }
    void Parse(int minimum)
    {
        if (++depth_ > maxDepth_) Fail(source_, "Expression nesting limit exceeded", DiagnosticCode::Limit);
        const auto left = code_.size();
        Atom();
        for (;;)
        {
            Space();
            const Operator* found = nullptr;
            // Longest operator wins: ===/!== precede ==/!=; malformed suffixes still fail.
            for (const auto& op : Operators)
                if (text_.compare(pos_, op.token.size(), op.token) == 0 &&
                    (!found || op.token.size() > found->token.size())) found = &op;
            if (!found || found->precedence < minimum) break;
            pos_ += found->token.size();
            const auto right = code_.size();
            Parse(found->precedence + (found->right ? 0 : 1));
            const bool leftIdentity = right == left + 1 && code_[left].op == ExprOp::ConstantIdentity;
            const bool rightIdentity = code_.size() == right + 1 && code_[right].op == ExprOp::ConstantIdentity;
            if (leftIdentity || rightIdentity)
            {
                const auto nullLiteral = [&](std::size_t index) {
                    return code_[index].op == ExprOp::Literal && code_[index].literal == 0.0f;
                };
                if (!identityTest_ || (found->op != ExprOp::Equal && found->op != ExprOp::NotEqual) ||
                    (!leftIdentity && (right != left + 1 || !nullLiteral(left))) ||
                    (!rightIdentity && (code_.size() != right + 1 || !nullLiteral(right))))
                    Fail(source_, "Constant buffer identity only supports == or != against another identity or zero");
                const auto test = identityTest_(code_[left].target, code_[right].target, found->op == ExprOp::Equal);
                code_.resize(left);
                code_.push_back(test);
            }
            else code_.push_back({found->op});
        }
        --depth_;
    }
public:
    ExpressionParser(std::string_view text, SourceLocation source, std::uint32_t depth,
                     std::function<ExprToken(std::string_view)> operand,
                     std::function<ExprToken(Target, Target, bool)> identityTest)
        : text_(LowerAscii(text)), source_(std::move(source)), operand_(std::move(operand)), identityTest_(std::move(identityTest)), maxDepth_(depth) {}
    Expression Compile()
    {
        Parse(1); Space();
        if (pos_ != text_.size()) Fail(source_, "Unsupported expression syntax at column " + std::to_string(pos_ + 1));
        std::uint32_t current = 0, maximum = 0;
        for (const auto& token : code_)
        {
            if (token.op == ExprOp::ConstantIdentity) Fail(source_, "Constant buffer identity requires an exact comparison");
            if (ExpressionOperand(token.op)) ++current;
            else if (token.op <= ExprOp::Not) { if (!current) Fail(source_, "Invalid unary expression"); }
            else { if (current < 2) Fail(source_, "Invalid binary expression"); --current; }
            maximum = (std::max)(maximum, current);
        }
        if (current != 1 || maximum > maxDepth_) Fail(source_, "Expression stack limit exceeded", DiagnosticCode::Limit);
        return {source_, std::move(code_), maximum};
    }
};

} // namespace gimi::detail
