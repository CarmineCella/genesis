// microlisp.cpp -- a minimal Lisp in C++17 (uLisp-flavoured subset).
//
// Design: global defun only, functions see only their own arguments and
// locals, immutable vector-backed lists, non-capturing lambda (a plain list),
// code and data share one type, tail calls reuse the frame, no GC (reference
// counting is enough because immutable values cannot form cycles).
//
// Build:  c++ -std=c++17 -O2 -o microlisp microlisp.cpp
// Run:    ./microlisp            (REPL)
//         ./microlisp file.lisp  (run a file)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

// ---------------------------------------------------------------- values
struct Val;
using List = std::vector<Val>;
using Ptr = std::shared_ptr<const List>;
using Sym = const std::string*;  // interned: equal names share one pointer
struct Prim { const char* name; size_t min; Val (*fn)(List&); };

struct Val {  // a null Ptr is nil, which is also the empty list and "false"
    std::variant<Ptr, double, std::string, Sym, const Prim*> v;
    Val() {}
    explicit Val(double d) : v(d) {}
    explicit Val(std::string s) : v(std::move(s)) {}
    explicit Val(Sym s) : v(s) {}
    explicit Val(const Prim* p) : v(p) {}
    explicit Val(List l) { if (!l.empty()) v = std::make_shared<const List>(std::move(l)); }
};

Sym intern(const std::string& s) {
    static std::set<std::string> table;
    return &*table.insert(s).first;
}
const Sym S_t = intern("t"), S_quote = intern("quote"), S_lambda = intern("lambda"),
          S_if = intern("if"), S_progn = intern("progn"), S_setq = intern("setq"),
          S_defun = intern("defun"), S_and = intern("and"), S_or = intern("or"),
          S_loop = intern("loop"), S_return = intern("return"),
          S_dotimes = intern("dotimes"), S_dolist = intern("dolist"), S_list = intern("list");

struct Eof {};              // the reader ran out of input
struct Return { Val v; };   // thrown by (return), caught by the enclosing loop
[[noreturn]] void fail(const std::string& m) { throw std::runtime_error(m); }

// --------------------------------------------------------------- printer
void print(const Val& x, std::ostream& o, bool readable = true) {
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) { o << "nil"; return; }
        o << '(';
        for (size_t i = 0; i < (*p)->size(); i++) { if (i) o << ' '; print((**p)[i], o, readable); }
        o << ')';
    } else if (auto d = std::get_if<double>(&x.v)) {
        char b[32]; snprintf(b, sizeof b, "%.10g", *d); o << b;
    } else if (auto s = std::get_if<std::string>(&x.v)) {
        if (readable) o << '"' << *s << '"'; else o << *s;
    } else if (auto y = std::get_if<Sym>(&x.v)) o << **y;
    else o << "#<" << std::get<const Prim*>(x.v)->name << '>';
}
std::string show(const Val& x, bool readable = true) {
    std::ostringstream o; print(x, o, readable); return o.str();
}

// ------------------------------------------------------- typed accessors
bool isList(const Val& x) { return std::holds_alternative<Ptr>(x.v); }
bool isSym(const Val& x) { return std::holds_alternative<Sym>(x.v); }
bool isStr(const Val& x) { return std::holds_alternative<std::string>(x.v); }
bool truthy(const Val& x) { auto p = std::get_if<Ptr>(&x.v); return !p || *p; }
Val boolean(bool b) { return b ? Val(S_t) : Val(); }
double num(const Val& x) {
    if (auto d = std::get_if<double>(&x.v)) return *d;
    fail("expected a number, got " + show(x));
}
const std::string& str(const Val& x) {
    if (auto s = std::get_if<std::string>(&x.v)) return *s;
    fail("expected a string, got " + show(x));
}
Sym sym(const Val& x) {
    if (auto s = std::get_if<Sym>(&x.v)) return *s;
    fail("expected a symbol, got " + show(x));
}
const List& lst(const Val& x) {
    static const List empty;
    if (auto p = std::get_if<Ptr>(&x.v)) return *p ? **p : empty;
    fail("expected a list, got " + show(x));
}
bool same(const Val& a, const Val& b) {  // structural equality
    if (a.v.index() != b.v.index()) return false;
    if (!isList(a)) return a.v == b.v;
    const List &x = lst(a), &y = lst(b);
    return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), same);
}

// ---------------------------------------------------------------- reader
struct Reader {
    std::string s;
    size_t i = 0;
    bool more() {  // skip blanks and ; comments, report whether input remains
        for (;;) {
            while (i < s.size() && isspace((unsigned char)s[i])) i++;
            if (i < s.size() && s[i] == ';') while (i < s.size() && s[i] != '\n') i++;
            else return i < s.size();
        }
    }
    Val read() {
        if (!more()) throw Eof{};
        char c = s[i++];
        if (c == '(') {
            List l;
            for (;;) {
                if (!more()) throw Eof{};
                if (s[i] == ')') { i++; return Val(std::move(l)); }
                l.push_back(read());
            }
        }
        if (c == ')') fail("unexpected )");
        if (c == '\'') { Val q = read(); return Val(List{Val(S_quote), q}); }
        if (c == '"') {
            std::string t;
            for (; i < s.size() && s[i] != '"'; i++) {
                if (s[i] == '\\' && i + 1 < s.size()) { i++; t += s[i] == 'n' ? '\n' : s[i]; }
                else t += s[i];
            }
            if (i >= s.size()) throw Eof{};
            i++;
            return Val(std::move(t));
        }
        size_t b = i - 1;
        while (i < s.size() && !isspace((unsigned char)s[i]) && !strchr("()\";", s[i])) i++;
        std::string t = s.substr(b, i - b);
        char* end;
        double d = strtod(t.c_str(), &end);
        if (end != t.c_str() && *end == 0) return Val(d);
        return t == "nil" ? Val() : Val(intern(t));
    }
};

// ------------------------------------------------------------- evaluator
using Frame = std::vector<std::pair<Sym, Val>>;  // one function call's variables
std::map<Sym, Val> funcs;                        // global: name -> prim or lambda list
Frame top;                                       // variables of the top level

Val eval(Val x, Frame* env);

Val* find(Frame& f, Sym s) {
    for (auto& b : f) if (b.first == s) return &b.second;
    return nullptr;
}
void setvar(Frame& f, Sym s, Val v) {
    if (Val* p = find(f, s)) *p = std::move(v); else f.emplace_back(s, std::move(v));
}
Val resolve(const Val& f) {  // a symbol names a global function; anything else is itself
    if (!isSym(f)) return f;
    auto it = funcs.find(sym(f));
    if (it == funcs.end()) fail("undefined function: " + show(f));
    return it->second;
}
Frame bind(const Val& fn, List& args) {  // fn is (lambda (params) body...)
    if (!isList(fn) || lst(fn).size() < 2 || !isSym(lst(fn)[0]) || sym(lst(fn)[0]) != S_lambda)
        fail("not a function: " + show(fn));
    const List& ps = lst(lst(fn)[1]);
    if (ps.size() != args.size())
        fail("wrong number of arguments, expected " + show(lst(fn)[1]));
    Frame f;
    for (size_t i = 0; i < ps.size(); i++) f.emplace_back(sym(ps[i]), std::move(args[i]));
    return f;
}
Val callPrim(const Prim* p, List& args) {
    if (args.size() < p->min) fail(std::string(p->name) + ": too few arguments");
    return p->fn(args);
}
Val call(const Val& f0, List& args) {  // used by funcall, apply, mapcar, sort
    Val f = resolve(f0);
    if (auto p = std::get_if<const Prim*>(&f.v)) return callPrim(*p, args);
    Frame fr = bind(f, args);
    Val r;
    for (size_t i = 2; i < lst(f).size(); i++) r = eval(lst(f)[i], &fr);
    return r;
}

Val eval(Val x, Frame* env) {
    Frame local;  // becomes the frame after a tail call
    for (;;) {    // each "continue" is a tail call: no C++ recursion
        if (isSym(x)) {
            if (sym(x) == S_t) return x;
            if (Val* p = find(*env, sym(x))) return *p;
            fail("unbound variable: " + show(x));
        }
        if (!truthy(x) || !isList(x)) return x;  // nil, numbers, strings, prims
        Ptr keep = std::get<Ptr>(x.v);           // keeps the form alive while x changes
        const List& l = *keep;
        Sym h = isSym(l[0]) ? sym(l[0]) : nullptr;
        auto need = [&](size_t n) { if (l.size() < n) fail("bad syntax: " + show(x)); };
        auto body = [&](size_t from) { for (size_t i = from; i < l.size(); i++) eval(l[i], env); };

        if (h == S_quote) { need(2); return l[1]; }
        if (h == S_lambda) return x;
        if (h == S_if) {
            need(3);
            if (truthy(eval(l[1], env))) x = l[2];
            else if (l.size() > 3) x = l[3];
            else return Val();
            continue;
        }
        if (h == S_progn) {
            if (l.size() == 1) return Val();
            for (size_t i = 1; i + 1 < l.size(); i++) eval(l[i], env);
            x = l.back();
            continue;
        }
        if (h == S_setq) {
            need(3);
            Val v;
            for (size_t i = 1; i + 1 < l.size(); i += 2) { v = eval(l[i + 1], env); setvar(*env, sym(l[i]), v); }
            return v;
        }
        if (h == S_defun) {  // (defun name (params) body...) stores (lambda (params) body...)
            need(3);
            List fn{Val(S_lambda)};
            fn.insert(fn.end(), l.begin() + 2, l.end());
            funcs[sym(l[1])] = Val(std::move(fn));
            return l[1];
        }
        if (h == S_and) {
            Val v(S_t);
            for (size_t i = 1; i < l.size() && truthy(v); i++) v = eval(l[i], env);
            return v;
        }
        if (h == S_or) {
            Val v;
            for (size_t i = 1; i < l.size() && !truthy(v); i++) v = eval(l[i], env);
            return v;
        }
        if (h == S_return) throw Return{l.size() > 1 ? eval(l[1], env) : Val()};
        if (h == S_loop) {
            try { for (;;) body(1); } catch (Return& r) { return r.v; }
        }
        if (h == S_dotimes || h == S_dolist) {  // (dotimes (i n) ...)  (dolist (x list) ...)
            need(2);
            if (lst(l[1]).size() < 2) fail("bad syntax: " + show(x));
            Sym var = sym(lst(l[1])[0]);
            Val seq = eval(lst(l[1])[1], env);
            try {
                if (h == S_dotimes) for (double k = 0, n = num(seq); k < n; k++) { setvar(*env, var, Val(k)); body(2); }
                else for (const Val& e : lst(seq)) { setvar(*env, var, e); body(2); }
            } catch (Return& r) { return r.v; }
            return Val();
        }

        Val f = resolve(l[0]);  // ordinary call: evaluate the arguments, then apply
        List args;
        for (size_t i = 1; i < l.size(); i++) args.push_back(eval(l[i], env));
        if (auto p = std::get_if<const Prim*>(&f.v)) return callPrim(*p, args);
        local = bind(f, args);  // tail call: replace the frame and loop
        env = &local;
        const List& b = lst(f);
        if (b.size() == 2) return Val();
        for (size_t i = 2; i + 1 < b.size(); i++) eval(b[i], env);
        x = b.back();
    }
}

void load(const std::string& path) {
    std::ifstream in(path);
    if (!in) fail("cannot open " + path);
    std::stringstream ss; ss << in.rdbuf();
    Reader r{ss.str()};
    try { while (r.more()) eval(r.read(), &top); }
    catch (Eof&) { fail("unexpected end of file in " + path); }
}

// ------------------------------------------------------------ primitives
#define P(name, min, ...) {name, min, [](List& a) -> Val { (void)a; __VA_ARGS__ }}
#define CMP(name, op) P(name, 2, for (size_t i = 0; i + 1 < a.size(); i++) \
    if (!(num(a[i]) op num(a[i + 1]))) return Val(); return Val(S_t);)

const Prim prims[] = {
    P("+", 0, double r = 0; for (auto& x : a) r += num(x); return Val(r);),
    P("*", 0, double r = 1; for (auto& x : a) r *= num(x); return Val(r);),
    P("-", 1, double r = num(a[0]); if (a.size() == 1) return Val(-r);
              for (size_t i = 1; i < a.size(); i++) r -= num(a[i]); return Val(r);),
    P("/", 1, double r = num(a[0]); if (a.size() == 1) return Val(1 / r);
              for (size_t i = 1; i < a.size(); i++) r /= num(a[i]); return Val(r);),
    P("mod", 2, double y = num(a[1]), r = std::fmod(num(a[0]), y);
                return Val(r != 0 && (r < 0) != (y < 0) ? r + y : r);),
    P("abs", 1, return Val(std::fabs(num(a[0])));),
    P("min", 1, double r = num(a[0]); for (auto& x : a) r = std::min(r, num(x)); return Val(r);),
    P("max", 1, double r = num(a[0]); for (auto& x : a) r = std::max(r, num(x)); return Val(r);),
    P("random", 1, double n = num(a[0]), r = std::rand() / (RAND_MAX + 1.0) * n;
                   return Val(n == std::floor(n) ? std::floor(r) : r);),
    CMP("=", ==), CMP("/=", !=), CMP("<", <), CMP(">", >), CMP("<=", <=), CMP(">=", >=),
    P("not", 1, return boolean(!truthy(a[0]));),
    P("null", 1, return boolean(!truthy(a[0]));),
    P("eq", 2, return boolean(a[0].v == a[1].v);),  // lists: same object
    P("equal", 2, return boolean(same(a[0], a[1]));),
    P("numberp", 1, return boolean(std::holds_alternative<double>(a[0].v));),
    P("stringp", 1, return boolean(isStr(a[0]));),
    P("symbolp", 1, return boolean(isSym(a[0]) || !truthy(a[0]));),
    P("listp", 1, return boolean(isList(a[0]));),
    P("list", 0, return Val(std::move(a));),
    P("cons", 2, List r{a[0]}; r.insert(r.end(), lst(a[1]).begin(), lst(a[1]).end()); return Val(std::move(r));),
    P("first", 1, const List& l = lst(a[0]); return l.empty() ? Val() : l[0];),
    P("rest", 1, const List& l = lst(a[0]); return l.size() < 2 ? Val() : Val(List(l.begin() + 1, l.end()));),
    P("nth", 2, double n = num(a[0]); const List& l = lst(a[1]);
                return n >= 0 && n < l.size() ? l[(size_t)n] : Val();),
    P("length", 1, return Val(double(isStr(a[0]) ? str(a[0]).size() : lst(a[0]).size()));),
    P("append", 0, List r; for (auto& x : a) r.insert(r.end(), lst(x).begin(), lst(x).end()); return Val(std::move(r));),
    P("reverse", 1, const List& l = lst(a[0]); return Val(List(l.rbegin(), l.rend()));),
    P("subseq", 2, size_t n = isStr(a[0]) ? str(a[0]).size() : lst(a[0]).size();
                   double b = num(a[1]), e = a.size() > 2 ? num(a[2]) : double(n);
                   if (b < 0 || b > e || e > n) fail("subseq: range out of bounds");
                   if (isStr(a[0])) return Val(str(a[0]).substr(size_t(b), size_t(e - b)));
                   return Val(List(lst(a[0]).begin() + size_t(b), lst(a[0]).begin() + size_t(e)));),
    P("assoc", 2, for (auto& e : lst(a[1])) if (isList(e) && truthy(e) && same(lst(e)[0], a[0])) return e;
                  return Val();),
    P("funcall", 1, List r(a.begin() + 1, a.end()); return call(a[0], r);),
    P("apply", 2, List r = lst(a[1]); return call(a[0], r);),
    P("mapcar", 2, size_t n = lst(a[1]).size(); List out;
                   for (size_t k = 2; k < a.size(); k++) n = std::min(n, lst(a[k]).size());
                   for (size_t i = 0; i < n; i++) {
                       List args;
                       for (size_t k = 1; k < a.size(); k++) args.push_back(lst(a[k])[i]);
                       out.push_back(call(a[0], args));
                   }
                   return Val(std::move(out));),
    P("sort", 2, List r = lst(a[0]);
                 std::stable_sort(r.begin(), r.end(), [&](const Val& x, const Val& y) {
                     List p{x, y}; return truthy(call(a[1], p)); });
                 return Val(std::move(r));),
    P("concatenate", 1, if (sym(a[0]) == S_list) { List r;  // (concatenate 'string "a" "b")
                            for (size_t i = 1; i < a.size(); i++) r.insert(r.end(), lst(a[i]).begin(), lst(a[i]).end());
                            return Val(std::move(r)); }
                        std::string r; for (size_t i = 1; i < a.size(); i++) r += str(a[i]);
                        return Val(std::move(r));),
    P("string=", 2, return boolean(str(a[0]) == str(a[1]));),
    P("princ-to-string", 1, return Val(show(a[0], false));),
    P("read-from-string", 1, Reader r{str(a[0])};
                             try { return r.read(); } catch (Eof&) { fail("read-from-string: incomplete expression"); }),
    P("print", 1, print(a[0], std::cout); std::cout << '\n'; return a[0];),
    P("princ", 1, print(a[0], std::cout, false); return a[0];),
    P("terpri", 0, std::cout << '\n'; return Val();),
    P("load", 1, load(str(a[0])); return Val(S_t);),
    P("eval", 1, Frame f; return eval(a[0], &f);),
};

// ------------------------------------------------------------------ main
int main(int argc, char** argv) {
    for (auto& p : prims) funcs[intern(p.name)] = Val(&p);
    if (argc > 1) {
        try { for (int i = 1; i < argc; i++) load(argv[i]); return 0; }
        catch (Return&) { std::cerr << "error: return outside a loop\n"; }
        catch (std::exception& e) { std::cerr << "error: " << e.what() << '\n'; }
        return 1;
    }
    std::string buf, line;
    while (std::cout << (buf.empty() ? "> " : "  ") << std::flush, std::getline(std::cin, line)) {
        buf += line + '\n';
        size_t done = 0;  // how much of buf has been read and evaluated
        try {
            Reader r{buf};
            while (r.more()) { Val v = eval(r.read(), &top); done = r.i; print(v, std::cout); std::cout << '\n'; }
            buf.clear();
        }
        catch (Eof&) { buf.erase(0, done); continue; }  // incomplete form: wait for more lines
        catch (Return&) { std::cerr << "error: return outside a loop\n"; }
        catch (std::exception& e) { std::cerr << "error: " << e.what() << '\n'; }
        buf.clear();
    }
}
