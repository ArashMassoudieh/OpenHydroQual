/*
 * OpenHydroQual - Codegen: Expression -> C++ emitter (implementation)
 * Copyright (C) 2025 EnviroInformatics, LLC
 */
#include "ExpressionEmitter.h"

#include <vector>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <charconv>
#include <array>

namespace ohqcg {

// Maps interpreter function names (3-char, no underscore, as stored in
// Expression::function) to the ohq:: runtime. _ekr/_gkr are handled separately
// because their first argument is a time series, not a value.
static std::string mapUnaryOrNary(const std::string& fn)
{
    if (fn == "exp") return "ohq::f_exp";
    if (fn == "log") return "ohq::f_log";
    if (fn == "abs") return "ohq::f_abs";
    if (fn == "sgn") return "ohq::sgn";
    if (fn == "sqr") return "ohq::f_sqr";
    if (fn == "sqt") return "ohq::f_sqt";
    if (fn == "pos") return "ohq::pos";
    if (fn == "hsd") return "ohq::hsd";
    if (fn == "min") return "ohq::f_min";
    if (fn == "max") return "ohq::f_max";
    if (fn == "mon") return "ohq::mon";
    if (fn == "mbs") return "ohq::mbs";
    if (fn == "lpw") return "ohq::lpw";
    if (fn == "ups") return "ohq::ups";
    if (fn == "bkw") return "ohq::bkw";
    return "";
}

std::string ExpressionEmitter::formatConstant(double v)
{
    // Shortest representation that round-trips to the exact same double, so the
    // generated code is both readable and bit-faithful to the model file.
    std::array<char, 64> buf{};
    std::string s;
    auto res = std::to_chars(buf.data(), buf.data() + buf.size(), v);
    if (res.ec == std::errc())
        s.assign(buf.data(), res.ptr);
    else {
        char tmp[64];
        std::snprintf(tmp, sizeof(tmp), "%.17g", v);
        s = tmp;
    }
    // ensure it reads as a double literal
    if (s.find('.') == std::string::npos &&
        s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos &&
        s.find("inf") == std::string::npos &&
        s.find("nan") == std::string::npos)
        s += ".0";
    return s;
}

int ExpressionEmitter::precedence(const std::string& op)
{
    if (op == "^") return 4;
    if (op == "*" || op == "/") return 3;
    if (op == "+" || op == "-") return 2;
    return 0;
}

bool ExpressionEmitter::rightAssoc(const std::string& op) { return op == "^"; }

std::string ExpressionEmitter::apply(const std::string& op, const std::string& l, const std::string& r)
{
    if (op == "^") return "ohq::powr(" + l + ", " + r + ")";
    // Expression::oprt regularizes EVERY division as val1/(val2+1e-23), so a
    // 0/0 (e.g. diffusion*area/length on a link lacking length -> all 0)
    // evaluates to 0 in the interpreter instead of NaN. Mirror it exactly.
    if (op == "/") return "ohq::div(" + l + ", " + r + ")";
    return "(" + l + " " + op + " " + r + ")";
}

Loc ExpressionEmitter::locationOf(const Expression& leaf)
{
    // Ask the node itself. This used to re-parse the trailing ".s" off
    // `leaf.text`, which silently yields `self` whenever the text does not
    // carry the suffix -- `pressure_head.s` in soil_free_outflow's flow is one
    // such node -- and the emitter then looked the quantity up on the link
    // rather than on the upstream block.
    switch (leaf.GetLocation()) {
        case Expression::loc::source:            return Loc::source;
        case Expression::loc::destination:       return Loc::destination;
        case Expression::loc::average_of_links:  return Loc::average_of_links;
        case Expression::loc::sum_of_links:      return Loc::sum_of_links;
        default: break;
    }
    // Fall back to the text suffix: a node built by hand rather than parsed
    // carries the suffix but not the flag.
    const std::string& t = leaf.text;
    auto dot = t.find_last_of('.');
    if (dot == std::string::npos || dot + 2 != t.size()) return Loc::self;
    char c = t[dot + 1];
    if (c == 's' || c == 'S') return Loc::source;
    if (c == 'e' || c == 'E') return Loc::destination;
    if (c == 'v' || c == 'V') return Loc::average_of_links;
    if (c == 't' || c == 'T') return Loc::sum_of_links;
    return Loc::self;
}

std::string ExpressionEmitter::translate(const Expression& e) const
{
    return emitNode(e);
}

std::string ExpressionEmitter::emitNode(const Expression& e) const
{
    if (e.param_constant_expression == "constant") {
        // Like a parameter node, a constant node may carry a function: `_sqr(16)` parses to
        // the leaf 16 with function "sqr" (Expression::calc applies it in its constant branch).
        const std::string c = formatConstant(e.constant);
        if (e.function.empty())
            return c;
        const std::string mapped = mapUnaryOrNary(e.function);
        if (mapped.empty())
            throw std::runtime_error("ExpressionEmitter: unsupported function _"
                                     + e.function + " on constant " + c);
        return mapped + "(" + c + ")";
    }

    if (e.param_constant_expression == "parameter") {
        Loc loc = locationOf(e);
        if (selfOverride_ && loc == Loc::self) loc = selfAs_;   // _ups/_bkw remap
        if (!ctx_.resolveValue)
            throw std::runtime_error("ExpressionEmitter: no value resolver");
        const std::string v = ctx_.resolveValue(e.parameter, loc);
        // A parameter node may carry a function: the parser folds `_pos(x)`
        // into the leaf for x rather than building a separate function node,
        // and Expression::calc ends its parameter branch with
        //     if (function.empty()) return out; else return func(function,out);
        // Ignoring it here silently dropped the clamp from expressions such as
        // soil_free_outflow's flow, `_pos(pressure_head.s)*K_eff/length*area`,
        // which would then let the free-drainage outlet draw water back up the
        // column whenever the soil was under suction.
        if (e.function.empty())
            return v;
        const std::string mapped = mapUnaryOrNary(e.function);
        if (mapped.empty())
            throw std::runtime_error("ExpressionEmitter: unsupported function _"
                                     + e.function + " on parameter '" + e.parameter + "'");
        return mapped + "(" + v + ")";
    }

    // expression node
    if (!e.function.empty())
        return emitFunction(e);

    // plain arithmetic over all terms (single argument group, no ';')
    return emitArithmetic(e, 0, static_cast<int>(e.terms.size()));
}

std::string ExpressionEmitter::emitFunction(const Expression& e) const
{
    // Split the terms into argument groups at ';' boundaries. A term whose sign
    // is ";" starts a new argument.
    const int n = static_cast<int>(e.terms.size());
    std::vector<std::pair<int,int>> groups; // [begin,end)
    int start = 0;
    for (int i = 1; i < n; ++i) {
        if (e.terms[i].sign == ";") { groups.emplace_back(start, i); start = i; }
    }
    groups.emplace_back(start, n);

    const std::string& fn = e.function;

    // Two-argument link forms of _ups / _bkw (advective upstream selection):
    //   _ups(a, b) = a>0 ? a*b(source) : a*b(dest)   [a evaluated on the link]
    //   _bkw(a, b) = (a(source)-a(dest))>0 ? b(source) : b(dest)
    if ((fn == "ups" || fn == "bkw") && groups.size() == 2) {
        const auto& g0 = groups[0];
        const auto& g1 = groups[1];
        if (fn == "ups") {
            const std::string a  = emitArithmetic(e, g0.first, g0.second);
            const std::string bs = emitArgWithSelf(e, g1.first, g1.second, Loc::source);
            const std::string bd = emitArgWithSelf(e, g1.first, g1.second, Loc::destination);
            return "((" + a + ") > 0.0 ? (" + a + ") * (" + bs + ") : (" + a + ") * (" + bd + "))";
        } else { // bkw
            const std::string as = emitArgWithSelf(e, g0.first, g0.second, Loc::source);
            const std::string ad = emitArgWithSelf(e, g0.first, g0.second, Loc::destination);
            const std::string bs = emitArgWithSelf(e, g1.first, g1.second, Loc::source);
            const std::string bd = emitArgWithSelf(e, g1.first, g1.second, Loc::destination);
            return "(((" + as + ") - (" + ad + ")) > 0.0 ? (" + bs + ") : (" + bd + "))";
        }
    }

    // Kernel functions: first argument is a time series handle.
    if (fn == "ekr" || fn == "gkr") {
        if (groups.empty()) throw std::runtime_error("_" + fn + " with no arguments");
        const Expression& tsLeaf = e.terms[groups[0].first];
        if (!ctx_.resolveSeries)
            throw std::runtime_error("ExpressionEmitter: no series resolver");
        const std::string handle = ctx_.resolveSeries(tsLeaf.parameter, locationOf(tsLeaf));
        std::string out = handle + "." + fn + "(" + ctx_.timeVar;
        for (size_t g = 1; g < groups.size(); ++g)
            out += ", " + emitArithmetic(e, groups[g].first, groups[g].second);
        out += ")";
        return out;
    }

    const std::string mapped = mapUnaryOrNary(fn);
    if (mapped.empty())
        throw std::runtime_error("ExpressionEmitter: unsupported function _" + fn);

    std::string out = mapped + "(";
    for (size_t g = 0; g < groups.size(); ++g) {
        if (g) out += ", ";
        out += emitArithmetic(e, groups[g].first, groups[g].second);
    }
    out += ")";
    return out;
}

std::string ExpressionEmitter::emitArgWithSelf(const Expression& parent, int begin, int end, Loc as) const
{
    const bool prevOv = selfOverride_; const Loc prevAs = selfAs_;
    selfOverride_ = true; selfAs_ = as;
    std::string out = emitArithmetic(parent, begin, end);
    selfOverride_ = prevOv; selfAs_ = prevAs;
    return out;
}

std::string ExpressionEmitter::emitArithmetic(const Expression& parent, int begin, int end) const
{
    if (begin >= end) return "0.0";

    // Build operand strings and binary operators for this run.
    // terms[begin].sign is the leading (unary) sign; terms[k].sign for k>begin
    // is the binary operator preceding operand k.
    std::vector<std::string> values;
    std::vector<std::string> ops;

    std::string first = emitNode(parent.terms[begin]);
    if (parent.terms[begin].sign == "-") first = "(-" + first + ")";
    values.push_back(first);

    for (int k = begin + 1; k < end; ++k) {
        ops.push_back(parent.terms[k].sign);        // "+","-","*","/","^"
        values.push_back(emitNode(parent.terms[k]));
    }

    if (ops.empty()) return values[0];

    // Shunting-yard over values/ops producing a fully-parenthesized C++ string.
    std::vector<std::string> outStack;
    std::vector<std::string> opStack;
    outStack.push_back(values[0]);

    auto popApply = [&]() {
        const std::string op = opStack.back(); opStack.pop_back();
        const std::string r = outStack.back(); outStack.pop_back();
        const std::string l = outStack.back(); outStack.pop_back();
        outStack.push_back(apply(op, l, r));
    };

    for (size_t i = 0; i < ops.size(); ++i) {
        const std::string& op = ops[i];
        while (!opStack.empty()) {
            const std::string& top = opStack.back();
            const int pt = precedence(top), po = precedence(op);
            if (pt > po || (pt == po && !rightAssoc(op))) popApply();
            else break;
        }
        opStack.push_back(op);
        outStack.push_back(values[i + 1]);
    }
    while (!opStack.empty()) popApply();
    return outStack.back();
}

} // namespace ohqcg
