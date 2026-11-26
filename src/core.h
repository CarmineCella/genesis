// core.h -- the Genesis interpreter: values, reader, evaluator and the core primitives
// (c) by Carmine-Emanuele Cella
//

#ifndef GENESIS_CORE_H
#define GENESIS_CORE_H

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeinfo>
#include <valarray>
#include <variant>
#include <vector>

namespace genesis {
// ------------------------------------------------------------------- 1. AST
struct Val;
struct Frame;
using List = std::vector<Val>;
using Ptr = std::shared_ptr<const List>;
using Array = std::valarray<double>;
using Num = std::shared_ptr<const Array>;
struct Sym {
    std::string n;
    bool operator==(const Sym& o) const {
        return n == o.n;
    }
};
// a primitive; sig: "x" required, "x?" optional, "..." any number more
struct Prim {
    const char *name, *sig;
    Val (*f)(List&, Frame&);  // f gets the arguments and the calling frame
    bool operator==(const Prim& o) const {
        return f == o.f;
    }
};
// a value; a null Ptr is nil, the empty list
struct Val {
    std::variant<Ptr, Num, std::string, Sym, Prim> v;
};
// a set of variables: one function call's, the top level's, or the global functions
struct Frame {
    std::map<std::string, Val> m;
    // the frame of the global functions (set by init); null in that frame itself
    Frame* up = nullptr;
    // in a top-level frame only: the functions frame, which it owns
    std::unique_ptr<Frame> own;
};

// ------------------------------------------------------ 2. helper functions
#ifndef MAX_DEPTH
// nested eval/read/print/load calls allowed; 512 needs less than 512 KB of C++ stack
#define MAX_DEPTH 512
#endif
inline const size_t LIMIT = 1 << 27;  // elements per array: 1 GB of doubles
inline thread_local int depth = 0;  // nested eval/read/print/load calls
// the user function and the primitive being run, for error messages
inline thread_local const std::string* fun = nullptr;
inline thread_local const char* prim = nullptr;
inline const std::string ANON = "fn";  // the name shown for a function called without one
// the host's callback: called on the interpreter's thread every 1024 evaluations, where it may
// read fun and depth; if it returns true the computation stops with "interrupted"
inline thread_local bool (*hook)() = nullptr;
inline thread_local unsigned ticks = 0;
// that stop: try does not catch it
struct Stop : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// a return on its way to its function, when it is thrown
struct Return : Stop {
    Val v;
    Return(Val x) : Stop("return outside a function"), v(std::move(x)) {}
};
// a return on its way to its function, when it is handed back as an ordinary value: only an
// eval called with stmt gives such a value, and its caller looks at once (see eval)
inline thread_local bool returning = false;

[[noreturn]] inline void fail(const std::string& m) {  // prefixes "function > primitive: "
    std::string w = fun ? *fun : "";
    if (prim) w += (w.empty() ? "" : " > ") + std::string(prim);
    throw std::runtime_error(w.empty() ? m : w + ": " + m);
}
// one per eval/read/print/load call: counts depth; restores the names for errors, also when an
// error passes
struct Guard {
    const std::string* saved = fun;
    const char* was = prim;
    Guard() {
        if (hook && !(++ticks % 1024) && hook()) throw Stop("interrupted");
        if (++depth > MAX_DEPTH) {
            depth--;
            fail("recursion too deep");
        }
    }
    ~Guard() {
        depth--;
        fun = saved;
        prim = was;
    }
};
// frees a list without recursing: its sub-lists queue up instead
inline void drop(const List* p) {
    // the queue of the outermost drop under way; a plain pointer, so it still works while the
    // program ends
    static thread_local std::vector<const List*>* dead = nullptr;
    if (dead) {
        dead->push_back(p);
        return;
    }
    std::vector<const List*> q;
    dead = &q;
    for (;; p = q.back(), q.pop_back()) {
        delete p;
        if (q.empty()) break;
    }
    dead = nullptr;
}
inline Val mk(List l) {
    return l.empty() ? Val{} : Val{Ptr(new List(std::move(l)), drop)};
}
inline Val vec(Array a) {
    return Val{std::make_shared<const Array>(std::move(a))};
}
inline Val num(double d) {
    return vec(Array(d, 1));
}
template <class T> bool is(const Val& x) {
    return std::holds_alternative<T>(x.v);
}
inline bool truthy(const Val& x) {
    if (auto p = std::get_if<Ptr>(&x.v)) return bool(*p);
    if (auto a = std::get_if<Num>(&x.v)) {
        for (double d : **a) if (d == 0) return false;
        return (*a)->size() > 0;
    }
    return true;
}
// raw: a string as it is; digits: of a number, with all the elements of an array; 0 is 15 digits,
// and the first 100 elements
inline void print(const Val& x, std::ostream& o, bool raw = false, int digits = 0) {
    Guard g;
    auto number = [&](double d) {  // as printf %g does it, but not through the host's locale
        char b[32];
        if (d != d) {
            o << "nan";
            return;
        }
        auto fmt = std::chars_format::general;
        o.write(b, std::to_chars(b, b + 32, d, fmt, digits ? digits : 15).ptr - b);
    };
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) {
            o << "nil";
            return;
        }
        o << '(';
        for (size_t i = 0; i < (*p)->size(); i++) {
            if (i) o << ' ';
            print((**p)[i], o, false, digits);
        }
        o << ')';
    } else if (auto a = std::get_if<Num>(&x.v)) {
        const Array& v = **a;
        if (v.size() == 1) return number(v[0]);
        o << '[';
        for (size_t i = 0; i < v.size() && (digits || i < 100); i++) {
            if (i) o << ' ';
            number(v[i]);
        }
        o << (!digits && v.size() > 100 ? " ...]" : "]");
    } else if (auto s = std::get_if<std::string>(&x.v)) {
        if (raw) {
            o << *s;
            return;
        }
        o << '"';
        for (char c : *s) {
            if (c == '\n') o << "\\n";
            else o << (c == '"' || c == '\\' ? "\\" : "") << c;
        }
        o << '"';
    } else if (auto y = std::get_if<Sym>(&x.v)) o << y->n;
    else o << '<' << std::get<Prim>(x.v).name << '>';
}
inline std::string text(const List& a) {  // the values joined, as print shows them
    std::ostringstream o;
    for (auto& x : a) print(x, o, true, 15);
    return o.str();
}
inline std::string show(const Val& x) {
    std::ostringstream o;
    print(x, o);
    return o.str();
}

// typed access: every type error in the language comes from these functions
template <class T> const T& as(const Val& x, const char* what) {
    if (auto p = std::get_if<T>(&x.v)) return *p;
    fail(std::string("expected ") + what + ", got " + show(x));
}
inline const Array& arr(const Val& x) {
    return *as<Num>(x, "a number");
}
inline double scalar(const Val& x) {
    if (arr(x).size() != 1) fail("expected a scalar, got " + show(x));
    return arr(x)[0];
}
inline const std::string& str(const Val& x) {
    return as<std::string>(x, "a string");
}
inline const std::string& sym(const Val& x) {
    return as<Sym>(x, "a symbol").n;
}
inline const List& lst(const Val& x) {
    static const List e;
    auto& p = as<Ptr>(x, "a list");
    return p ? *p : e;
}
inline size_t length(const Val& x) {  // of a list, a string or an array
    if (is<Ptr>(x)) return lst(x).size();
    if (is<std::string>(x)) return str(x).size();
    if (is<Num>(x)) return arr(x).size();
    fail("expected a list, a string or an array, got " + show(x));
}
// an integer in [0, limit); -k counts back from wrap; NaN fails
inline size_t index(double d, size_t limit, size_t wrap = 0) {
    double k = d < 0 ? d + double(wrap) : d;
    if (!(k >= 0 && k < double(limit) && std::trunc(k) == k))
        fail("index out of range: " + show(num(d)));
    return size_t(k);
}
inline size_t index(const Val& x, size_t limit, size_t wrap = 0) {
    return index(scalar(x), limit, wrap);
}
inline bool equal(const Val& a, const Val& b) {  // structural equality; primitives by identity
    Guard g;
    if (a.v.index() != b.v.index()) return false;
    if (is<Num>(a)) {
        const Array &x = arr(a), &y = arr(b);
        return x.size() == y.size() && (x.size() == 0 || (x == y).min());
    }
    if (is<Ptr>(a)) {
        const List &x = lst(a), &y = lst(b);
        return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), equal);
    }
    return a.v == b.v;
}

// ------------------------------------------------------------- 3. scan/read
// the next token, "" at end of input; a string token keeps its opening "
inline std::string scan(std::istream& in) {
    std::string tok;
    for (int c = in.get(); c != EOF; c = in.get()) {
        // inside a name # is a character like any other: it starts a comment only between tokens
        if ((c == '#' && !tok.empty()) || (!isspace(c) && !(c && strchr("\"#()[]{}'", c)))) {
            tok += char(c);
            continue;
        }
        if (!tok.empty()) {
            in.unget();  // the delimiter is the next token: leave it
            return tok;
        }
        if (c == '\n') return "\n";  // the end of a line is a token: it ends a statement
        if (isspace(c)) continue;
        if (c == '#') {  // a comment: up to the end of the line, which stays to be read
            while ((c = in.get()) != EOF && c != '\n') {}
            if (c == '\n') in.unget();
            continue;
        }
        if (c != '"') return std::string(1, c);
        for (c = in.get(); c != '"'; c = in.get()) {
            if (c == EOF) fail("unterminated string");
            if (c == '\\') {
                c = in.get();
                if (c == 'n') c = '\n';
            }
            tok += char(c);
        }
        return '"' + tok;
    }
    return tok;
}
inline std::string next(std::istream& in) {  // the next token that is not a line end
    std::string t;
    do t = scan(in);
    while (t == "\n");
    return t;
}
inline Val read(std::istream& in, const std::string& t, bool data = false);
// a line, from token t: a name and its arguments, read as the call (name arguments...);
// t becomes the token that ended the line
inline Val statement(std::istream& in, std::string& t, bool top) {
    Guard g;
    List l;
    for (; !t.empty() && t != "\n" && t != "}"; t = scan(in)) l.push_back(read(in, t));
    if (l.empty() || (top && t == "}"))
        fail(t.empty() ? "unexpected end of input" : "unexpected " + t);
    if (l.size() == 1 && !is<Sym>(l[0]))
        fail("a statement starts with a name, got " + show(l[0]));
    if (!top && is<Sym>(l[0]) && sym(l[0]) == "def") fail("def inside another form");
    return mk(std::move(l));
}
// the datum that starts with token t; data: it is quoted, or read as data from a file
inline Val read(std::istream& in, const std::string& t, bool data) {
    Guard g;
    if (t.empty()) fail("unexpected end of input");
    if (t == "(") {  // a call inside a statement: between its parentheses line ends do not count
        List l;
        for (std::string u = next(in); u != ")"; u = next(in)) l.push_back(read(in, u, data));
        if (!data && !l.empty() && is<Sym>(l[0]) && sym(l[0]) == "def")
            fail("def inside another form");
        return mk(std::move(l));
    }
    if (t == "{") {  // a block: the statements up to }, as (do statement...)
        List l{Val{Sym{"do"}}};
        for (std::string u = next(in); u != "}"; u = u == "\n" ? next(in) : u)
            l.push_back(statement(in, u, false));
        return mk(std::move(l));
    }
    if (t == "[") {  // array literal: scalars only
        std::vector<double> v;
        for (std::string u = next(in); u != "]"; u = next(in)) {
            Val e = read(in, u);
            if (!is<Num>(e))
                fail("an array literal holds numbers only, got " + show(e) +
                     "; to build one from values use (cat x y ...)");
            v.push_back(scalar(e));
        }
        return vec(Array(v.data(), v.size()));
    }
    if (t == ")" || t == "]" || t == "}") fail("unexpected " + t);
    if (t == "'") return mk(List{Val{Sym{"quote"}}, read(in, next(in), true)});
    if (t[0] == '"') return Val{t.substr(1)};
    if (t == "inf" || t == "-inf" || t == "nan")
        return num(t[0] == 'n' ? NAN : t[0] == '-' ? -INFINITY : INFINITY);
    // perhaps a number: read in the C locale, whatever the host's
    if (t.find_first_not_of("0123456789+-.eE") == t.npos) {
        std::istringstream s(t);
        s.imbue(std::locale::classic());
        double d;
        if (s >> d && s.peek() == EOF) return num(d);
    }
    return t == "nil" ? Val{} : Val{Sym{t}};
}

// ------------------------------------------------------------------ 4. eval
// a special form and its arguments, written as for a primitive
struct Form { std::string_view name; const char* sig; };
// the order of the table
enum { QUOTE, FN, IF, PROGN, WHILE, SET, DEFUN, AND, OR, TRY, RETURN, CALL };
// a body is one form: a block { ... } holds several statements
inline const Form forms[] = {
    {"quote", "x"},                     /// The argument itself, not evaluated. `'x` is short for
                                        /// `(quote x)`.
    {"fn", "params body"},              /// A function without a name; `body` is one form.
    {"if", "test then else?"},          /// `then` if `test` is true, otherwise `else` (or `nil`).
    {"do", "..."},                      /// Runs the forms in order; the value of the last. A block,
                                        /// statements between braces, is read as a `do`.
    {"while", "test body"},             /// Repeats `body` while `test` is true; `nil`.
    {"set", "name value"},              /// Gives `name` the value; creates it if new.
    {"def", "name params body"},        /// Defines a global function; `body` is one form. Top level
                                        /// only.
    {"and", "..."},                     /// The first false value, or the last value.
    {"or", "..."},                      /// The first true value, or the last value.
    {"try", "form name handler"},       /// The value of `form`; if it fails, the error message goes
                                        /// in the variable `name` and the value is that of
                                        /// `handler`.
    {"return", "value"},                /// Leaves the function at once, with `value` as its result.
                                        /// At the top level of a file it ends the file.
};
// n arguments given: fails with the usage, if the signature does not allow that
inline void arity(const char* name, const char* sig, size_t n) {
    size_t lo = 0, opt = 0;
    bool any = false;
    for (const char* p = sig; *p; p++) {
        if (*p == ' ' || (p[1] != ' ' && p[1])) continue;  // not the last character of a word
        if (*p == '.') any = true;
        else if (*p == '?') opt++;
        else lo++;
    }
    if (n < lo || (!any && n > lo + opt))
        fail(std::string("expected (") + name + (*sig ? " " : "") + sig + ")");
}
inline Frame& globals(Frame& e) {
    return e.up ? *e.up : e;
}
// f is (fn (params) body); g is the global frame
inline Frame bind(const Val& f, List& args, Frame* g) {
    if (!is<Ptr>(f) || lst(f).size() != 3 || !is<Sym>(lst(f)[0]) || sym(lst(f)[0]) != "fn")
        fail("not a function: " + show(f));
    const List& ps = lst(lst(f)[1]);
    if (ps.size() != args.size()) fail("wrong number of arguments, expected " + show(lst(f)[1]));
    Frame fr;
    fr.up = g;
    for (size_t i = 0; i < ps.size(); i++) fr.m[sym(ps[i])] = args[i];
    if (fr.m.size() != ps.size()) fail("duplicate parameter in " + show(lst(f)[1]));
    return fr;
}
// a primitive call: arity checked here, named for errors
inline Val run(const Prim& p, List& args, Frame& e) {
    const char* saved = prim;
    prim = p.name;
    arity(p.name, p.sig, args.size());
    Val r = p.f(args, e);
    prim = saved;
    return r;
}
inline Val eval(Val x, Frame* env, bool stmt = false) {  // stmt: the caller looks at "returning"
    Guard guard;
    Frame* g = &globals(*env);  // the functions
    Frame local;  // becomes the frame after a tail call
    // after a statement that gave v: has it returned? Then this eval comes back with v at once
    auto returned = [&](const Val& v) {
        if (!returning) return false;
        if (env == &local) returning = false;  // this eval entered the function: it ends here
        else if (!stmt) {  // the caller does not look: the return goes on as an exception
            returning = false;
            throw Return(v);
        }
        return true;
    };
    for (;;) {  // each "continue" is a tail call: the loop replaces C++ recursion
        try {
            if (auto s = std::get_if<Sym>(&x.v)) {  // a local variable, else a global function
                auto it = env->m.find(s->n);
                if (it != env->m.end()) return it->second;
                it = g->m.find(s->n);
                if (it == g->m.end()) fail("unbound: " + s->n);
                return it->second;
            }
            if (!is<Ptr>(x) || !std::get<Ptr>(x.v)) return x;  // a number, string, primitive, nil
            Ptr keep = std::get<Ptr>(x.v);  // keeps this form alive while x moves on
            const List& l = *keep;
            std::string_view h;
            if (is<Sym>(l[0])) h = sym(l[0]);
            int form = 0;
            while (form < CALL && h != forms[form].name) form++;
            if (form < CALL) arity(forms[form].name.data(), forms[form].sig, l.size() - 1);

            switch (form) {
            case QUOTE: return l[1];
            case FN: return x;
            case IF:
                if (truthy(eval(l[1], env))) x = l[2];
                else if (l.size() > 3) x = l[3];
                else return Val{};
                continue;
            case PROGN:
                if (l.size() == 1) return Val{};
                for (size_t i = 1; i + 1 < l.size(); i++) {
                    Val v = eval(l[i], env, true);
                    if (returned(v)) return v;
                }
                x = l.back();
                continue;
            case WHILE:
                while (truthy(eval(l[1], env))) {
                    Val v = eval(l[2], env, true);
                    if (returned(v)) return v;
                }
                return Val{};
            case SET: return env->m[sym(l[1])] = eval(l[2], env);
            case DEFUN: {  // (def name (params) body) stores (fn (params) body) as a global
                const std::string& name = sym(l[1]);
                auto old = g->m.find(name);
                // a primitive or a special form cannot be redefined
                bool fixed = old != g->m.end() && !is<Ptr>(old->second);
                for (auto& s : forms) fixed = fixed || name == s.name;
                if (fixed) fail("cannot redefine " + name);
                std::map<std::string, int> seen;  // parameters must be symbols, all different
                for (auto& p : lst(l[2]))
                    if (seen[sym(p)]++) fail("duplicate parameter " + sym(p));
                List f{Val{Sym{"fn"}}};
                f.insert(f.end(), l.begin() + 2, l.end());
                g->m[name] = mk(f);
                return l[1];
            }
            case AND:
            case OR:  // stop at the first value that decides the result; the last is a tail call
                if (l.size() == 1) return num(form == AND);
                for (size_t i = 1; i + 1 < l.size(); i++) {
                    Val v = eval(l[i], env);
                    if (truthy(v) != (form == AND)) return v;
                }
                x = l.back();
                continue;
            case TRY: {  // the handler is a tail call; the form is not: the try must stay to catch
                const std::string& name = sym(l[2]);
                try {
                    Val v = eval(l[1], env, true);
                    returned(v);  // a return passes through the try
                    return v;
                } catch (Stop&) {
                    throw;
                } catch (std::exception& e) {
                    env->m[name] = Val{std::string(e.what())};
                }
                x = l[3];
                continue;
            }
            case RETURN: {  // last in a function it is a tail call; from deeper it goes up to it
                if (env == &local) {
                    x = l[1];
                    continue;
                }
                if (!stmt) throw Return(eval(l[1], env));
                Val v = eval(l[1], env);
                returning = true;
                return v;
            }
            }

            Val f = eval(l[0], env);  // an ordinary call: the head is an expression like any other
            List args;
            args.reserve(l.size() - 1);
            for (size_t i = 1; i < l.size(); i++) args.push_back(eval(l[i], env));
            if (auto p = std::get_if<Prim>(&f.v)) return run(*p, args, *env);
            auto name = g->m.end();  // the function's name, for errors; a local name is not one
            if (is<Sym>(l[0]) && !env->m.count(sym(l[0]))) name = g->m.find(sym(l[0]));
            fun = name == g->m.end() ? &ANON : &name->first;
            local = bind(f, args, g);  // tail call: replace the frame and loop on the body
            env = &local;
            x = lst(f)[2];
        } catch (Return& r) {  // caught by the eval that entered the function
            if (env != &local) throw;
            return r.v;
        }
    }
}
// f applied to evaluated arguments: used by apply, map and build
inline Val call(const Val& f, List& args, Frame& e) {
    if (auto p = std::get_if<Prim>(&f.v)) return run(*p, args, e);
    Guard guard;
    fun = &ANON; prim = nullptr;
    Frame fr = bind(f, args, &globals(e));
    try {
        Val v = eval(lst(f)[2], &fr, true);
        returning = false;  // a return in the body ends here
        return v;
    } catch (Return& t) {
        return t.v;
    }
}

// ------------------------------------------------------------ 5. primitives
// the array library (from Vuza): every operator broadcasts a scalar against an array
template <class Op, class R> R broadcast(const Array& x, const Array& y) {
    if (x.size() == y.size()) return Op()(x, y);
    if (x.size() == 1) return Op()(x[0], y);
    if (y.size() == 1) return Op()(x, y[0]);
    fail("incompatible sizes");
}
// (+ a b c ...); (- x) is (- Unit x): Unit is 0 for + and -, 1 for * and /
template <class Op, int Unit> Val arith(List& a, Frame&) {
    if (a.size() == 1) return vec(broadcast<Op, Array>(Array(double(Unit), 1), arr(a[0])));
    Array r = broadcast<Op, Array>(arr(a[0]), arr(a[1]));
    for (size_t i = 2; i < a.size(); i++) r = broadcast<Op, Array>(r, arr(a[i]));
    return vec(std::move(r));
}
template <class Op> Val compare(List& a, Frame&) {  // elementwise, 1 or 0
    std::valarray<bool> mask = broadcast<Op, std::valarray<bool>>(arr(a[0]), arr(a[1]));
    Array r(0.0, mask.size());
    r[mask] = 1.0;
    return vec(std::move(r));
}
template <double (*F)(double)> Val unary(List& a, Frame&) {
    return vec(Array(arr(a[0]).apply(F)));
}
struct Pow {
    template <class X, class Y> Array operator()(const X& x, const Y& y) const {
        return std::pow(x, y);
    }
};
inline Val range(List& a, Frame&) {  // (range start? end step?), end excluded
    double start = a.size() > 1 ? scalar(a[0]) : 0, end = scalar(a[a.size() > 1]);
    double step = a.size() > 2 ? scalar(a[2]) : 1;
    double n = std::ceil((end - start) / step);  // nan or inf for a zero step or infinite bounds
    if (!std::isfinite(step) || !(n <= double(LIMIT))) fail("invalid range");
    Array r(size_t(std::max(n, 0.0)));
    for (size_t k = 0; k < r.size(); k++) r[k] = std::fma(double(k), step, start);
    return vec(std::move(r));
}
// (build n f extra...): (f i extra...) for i below n; an array if all are scalars, else a list
inline Val build(List& a, Frame& e) {
    size_t n = index(a[0], LIMIT + 1);
    std::vector<double> v;  // the results while they are all scalars
    List r;  // all of them, from the first that is not
    for (size_t i = 0; i < n; i++) {
        List args(a.begin() + 1, a.end());
        args[0] = num(double(i));
        Val x = call(a[1], args, e);
        if (r.empty() && is<Num>(x) && arr(x).size() == 1) {
            v.push_back(arr(x)[0]);
            continue;
        }
        if (r.empty()) for (double d : v) r.push_back(num(d));
        r.push_back(std::move(x));
    }
    return r.empty() ? vec(Array(v.data(), v.size())) : mk(std::move(r));
}
inline Val item(const Val& x, size_t i) {  // element i of a list, a string or an array
    if (is<Ptr>(x)) return lst(x)[i];
    if (is<std::string>(x)) return Val{std::string(1, str(x)[i])};
    return num(arr(x)[i]);
}
// (map f seq extra...): the list of (f x extra...) for each element x of seq
inline Val map(List& a, Frame& e) {
    List r(length(a[1]));
    for (size_t i = 0; i < r.size(); i++) {
        List args(a.begin() + 1, a.end());
        args[0] = item(a[1], i);
        r[i] = call(a[0], args, e);
    }
    return mk(std::move(r));
}
// (slice x start end? step?), end excluded: arrays, lists, strings
inline Val slice(List& a, Frame&) {
    size_t n = length(a[0]), s = index(a[1], n + 1, n);
    size_t e = a.size() > 2 ? index(a[2], n + 1, n) : n;
    size_t step = a.size() == 4 ? index(a[3], LIMIT) : 1;
    if (e < s || step == 0) fail("invalid range");
    if (is<Num>(a[0])) return vec(Array(arr(a[0])[std::slice(s, (e - s + step - 1) / step, step)]));
    List l;
    std::string t;
    for (size_t i = s; i < e; i += step) {
        if (is<Ptr>(a[0])) l.push_back(lst(a[0])[i]);
        else t.push_back(str(a[0])[i]);
    }
    return is<Ptr>(a[0]) ? mk(std::move(l)) : Val{t};
}
inline Val cat(List& a, Frame&) {  // (cat x ...): all arrays, all lists or all strings
    if (is<std::string>(a[0])) {
        std::string r;
        for (auto& x : a) r += str(x);
        return Val{r};
    }
    if (is<Ptr>(a[0])) {
        List r;
        for (auto& x : a) r.insert(r.end(), lst(x).begin(), lst(x).end());
        return mk(std::move(r));
    }
    size_t n = 0, k = 0;
    for (auto& x : a) n += arr(x).size();
    Array r(n);
    for (auto& x : a) for (double d : arr(x)) r[k++] = d;
    return vec(std::move(r));
}
// (at x i): an element of an array, a list or a string; -1 is the last
inline Val at(List& a, Frame&) {
    return item(a[0], index(a[1], length(a[0]), length(a[0])));
}
// (pick x i): the elements of x at the indices in array i, as a sequence of the type of x
inline Val pick(List& a, Frame&) {
    size_t n = length(a[0]);
    const Array& at = arr(a[1]);
    if (is<Num>(a[0])) {
        Array r(at.size());
        for (size_t k = 0; k < r.size(); k++) r[k] = arr(a[0])[index(at[k], n, n)];
        return vec(std::move(r));
    }
    List l;
    std::string t;
    for (double d : at) {
        if (is<Ptr>(a[0])) l.push_back(lst(a[0])[index(d, n, n)]);
        else t.push_back(str(a[0])[index(d, n, n)]);
    }
    return is<Ptr>(a[0]) ? mk(std::move(l)) : Val{t};
}
inline Val array_to_list(List& a, Frame&) {
    List r;
    for (double d : arr(a[0])) r.push_back(num(d));
    return mk(std::move(r));
}
inline Val list_to_array(List& a, Frame&) {  // the list must hold scalars
    std::vector<double> v;
    for (auto& x : lst(a[0])) v.push_back(scalar(x));
    return vec(Array(v.data(), v.size()));
}
// max and min: the element that Op puts first; nan if any element is nan
template <class Op> Val extreme(List& a, Frame&) {
    if (!arr(a[0]).size()) fail("empty array");
    double m = arr(a[0])[0];
    for (double d : arr(a[0])) if (Op()(d, m) || d != d) m = d;
    return num(m);
}

inline Val where(List& a, Frame&) {  // the indices of the elements that are not 0
    std::vector<double> v;
    for (size_t i = 0; i < arr(a[0]).size(); i++)
        if (arr(a[0])[i] != 0) v.push_back(double(i));
    return vec(Array(v.data(), v.size()));
}
inline Val type(List& a, Frame&) {  // the names follow the order of the variant in Val
    static const char* n[] = {"list", "number", "string", "symbol", "primitive"};
    return Val{Sym{n[a[0].v.index()]}};
}
inline Val apply(List& a, Frame&
                 e) {  // (apply f x ... list): f on the x's, then the elements of list
    List r(a.begin() + 1, a.end() - 1);
    r.insert(r.end(), lst(a.back()).begin(), lst(a.back()).end());
    return call(a[0], r, e);
}
inline Val print_all(List& a, Frame&) {
    for (auto& x : a) print(x, std::cout, true, 15);
    return a.back();
}
inline Val names(List&, Frame& e) {  // the names of the variables here, and of the global functions
    List vars, funs;
    for (auto& [k, v] : e.m) vars.push_back(Val{Sym{k}});
    for (auto& [k, v] : globals(e).m) funs.push_back(Val{Sym{k}});
    return mk(List{mk(std::move(vars)), mk(std::move(funs))});
}
inline Val help(List& a, Frame&
                e) {  // (help what?): how to call what, a name or a function; or all
    std::string want;
    if (!a.empty() && is<Sym>(a[0])) want = sym(a[0]);
    if (!a.empty() && is<std::string>(a[0])) want = str(a[0]);
    bool found = a.empty();
    for (auto& f : forms) {
        if (!a.empty() && want != f.name) continue;
        std::cout << '(' << f.name << ' ' << f.sig << ")\n";
        found = true;
    }
    for (auto& [k, v] : globals(e).m) {
        if (!a.empty() && want != k && !(want.empty() && a[0].v == v.v)) continue;
        std::cout << '(' << k;
        if (auto p = std::get_if<Prim>(&v.v)) std::cout << (*p->sig ? " " : "") << p->sig;
        else for (auto& q : lst(lst(v)[1])) std::cout << ' ' << sym(q);
        std::cout << ")\n";
        found = true;
    }
    if (!found) fail("nothing is called " + show(a[0]));
    return Val{};
}

// the table: name in the language, signature, C++ function. A comment that starts with three
// slashes is the manual's text for the entry of its line, and goes on in such comments on the
// lines below; [Title] opens a group (see docs/reference.py)
#define P(name, sig, ...) Prim{name, sig, [](List& a, Frame&) -> Val { __VA_ARGS__ }}
#define U(name, f) Prim{name, "x", unary<f>}
#define C(name, op) Prim{name, "x y", compare<op>}
inline const Prim prims[] = {
    Prim{"+", "x ...", arith<std::plus<>, 0>},  /// [Arithmetic, element by element] Sum.
    Prim{"-", "x ...", arith<std::minus<>, 0>},  /// Difference; with one argument, the negative.
    Prim{"*", "x ...", arith<std::multiplies<>, 1>},  /// Product.
    Prim{"/", "x ...", arith<std::divides<>, 1>},  /// Quotient; with one argument, the reciprocal.
    Prim{"pow", "x y", arith<Pow, 1>},  /// `x` to the power `y`.
    C("<", std::less<>),                /// [Comparison, element by element, 1 or 0] Less than.
    C("<=", std::less_equal<>),         /// Less than or equal.
    C("=", std::equal_to<>),            /// Equal (numbers).
    C(">", std::greater<>),             /// Greater than.
    C(">=", std::greater_equal<>),      /// Greater than or equal.
    C("/=", std::not_equal_to<>),       /// Not equal.
    U("abs", std::fabs),                /// [Mathematics, element by element] Absolute value.
    U("sqrt", std::sqrt),               /// Square root.
    U("exp", std::exp),                 /// e to the power `x`.
    U("log", std::log),                 /// Natural logarithm.
    U("floor", std::floor),             /// Largest whole number not above `x`.
    U("sin", std::sin),                 /// Sine (radians).
    U("cos", std::cos),                 /// Cosine.
    U("tan", std::tan),                 /// Tangent.
    U("atan", std::atan),               /// Arc tangent.
    Prim{"range", "start? end step?", range},  /// [Sequences: lists, strings, arrays] Numbers from
                                               /// `start` (0) up to, not including, `end`, by
                                               /// `step` (1).
    Prim{"build", "n f ...", build},    /// `(f i ...)` for `i` from 0 to `n`-1: an array if all
                                        /// results are single numbers, else a list.
    Prim{"map", "f seq ...", map},      /// The list of `(f x ...)` for each element `x` of `seq`;
                                        /// the other arguments are given to every call.
    Prim{"slice", "x start end? step?", slice},  /// Elements from `start` up to, not including,
                                                 /// `end`, by `step`.
    Prim{"cat", "x ...", cat},          /// The sequences joined; all of the same kind.
    Prim{"at", "x i", at},              /// Element `i`; a negative `i` counts from the end.
    Prim{"pick", "x i", pick},          /// The elements at the indices in array `i`, as a sequence
                                        /// of the kind of `x`.
    Prim{"array->list", "x", array_to_list},  /// The elements as a list.
    Prim{"list->array", "l", list_to_array},  /// A list of numbers as an array.
    Prim{"where", "x", where},          /// The indices of the elements of an array that are not 0.
    P("sum", "x", return num(arr(a[0]).size() ? arr(a[0]).sum() : 0);),
        /// Sum of the elements; 0 for an empty array.
    Prim{"max", "x", extreme<std::greater<>>},  /// Largest element; `nan` if any element is.
    Prim{"min", "x", extreme<std::less<>>},  /// Smallest element; `nan` if any element is.
    P("length", "x", return num(double(length(a[0])));),
        /// Number of elements.
    P("list", "...", return mk(a);),    /// [Values] A list of the arguments.
    P("equal", "a b", return num(equal(a[0], a[1]));),  /// 1 if the two values are the same in kind
                                                        /// and content, else 0.
    Prim{"type", "x", type},            /// `number`, `string`, `symbol`, `list` or `primitive`.
    Prim{"apply", "f ... list", apply},  /// Calls `f` with the given arguments followed by the
                                         /// elements of `list`.
    P("str", "...", return Val{text(a)};),  /// The printed forms of the arguments, joined into a
                                            /// string.
    P("error", "...", fail(text(a));),  /// Stops with the arguments, joined, as the message.
    Prim{"print", "x ...", print_all},  /// [Output] Prints the arguments one after the other (a
                                        /// string without quotes); gives the last.
    Prim{"env", "", names},             /// [Inspection] Two lists of names: the variables of the
                                        /// place where it is called, and the global functions.
    Prim{"help", "what?", help},        /// Prints how to call the form or function named by, or
                                        /// equal to, `what`; with no argument, all of them.
};
#undef P
#undef U
#undef C

// ------------------------------------------------------------- 6. interface
// gives an interpreter the primitives of a table, such as a library's
template <class T> void add(Frame& env, const T& table) {
    for (auto& p : table)
        if (!globals(env).m.emplace(p.name, Val{p}).second)
            fail(std::string("already defined: ") + p.name);
}
inline void repl(Frame& env) {  // for each line: print (eval (statement))
    for (;;) {
        std::cout << "> " << std::flush;
        std::string t;
        try {
            t = scan(std::cin);
            if (t.empty()) break;
            if (t == "\n") continue;  // an empty line
            Val s = statement(std::cin, t, true);
            if (hook) hook();  // a stop asked for before the statement was complete is not for it
            print(eval(s, &env), std::cout);
            std::cout << '\n';
        } catch (Return& r) {  // a return at the prompt shows its value
            print(r.v, std::cout);
            std::cout << '\n';
        } catch (std::exception& e) {
            // a stop of the host's own kind, such as an exit, is not for the prompt: it goes up
            if (dynamic_cast<Stop*>(&e) && typeid(e) != typeid(Stop)) throw;
            std::cerr << "error: " << e.what() << '\n';
            // if the error came while reading, the rest of the line is dropped
            if (t != "\n") std::cin.ignore(1 << 30, '\n');
        }
    }
}
}
#endif // GENESIS_CORE_H

// eof

