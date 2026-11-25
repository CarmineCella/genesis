// genesis.cpp -- the Genesis core.
//
// Values: list, number, string, symbol, primitive. A number is a valarray<double>; a scalar
// is an array of size 1. A lambda is a list. Lists and arrays are immutable and shared.
// Nine special forms: quote lambda if progn while setq defun and or.
// Functions are global and are ordinary values; a body sees only its own arguments and
// locals. defun is legal only as a top-level form (checked by the reader).
// False is nil (the empty list) and any number that is empty or contains a zero.
//
// Build:  c++ -std=c++17 -O2 -o genesis genesis.cpp
// Run:    ./genesis                  (REPL)
//         ./genesis a.lisp b.lisp    (load the files in order)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <valarray>
#include <variant>
#include <vector>

// ---------------------------------------------------------------- 1. values
struct Val;
using List = std::vector<Val>;
using Ptr = std::shared_ptr<const List>;
using Array = std::valarray<double>;
using Num = std::shared_ptr<const Array>;
struct Sym { std::string n; bool operator==(const Sym& o) const { return n == o.n; } };
struct Prim {  // sig: "x" required, "x?" optional, "..." any number more; lo and hi are worked out from it
    const char *name, *sig; Val (*f)(List&); int lo = 0, hi = 0;
    bool operator==(const Prim& o) const { return f == o.f; }
};
struct Val { std::variant<Ptr, Num, std::string, Sym, Prim> v; };  // null Ptr = nil = empty list
struct Frame { std::map<std::string, Val> m; };                    // one function call's variables

std::vector<const List*> dead;  // lists waiting to be freed; declared first, so destroyed last
std::map<std::string, Val> G;   // the only globals: functions, name -> primitive or (lambda (params) body...)
Frame top;                      // variables of the top level

// safety: depth guard, error context, iterative free
#ifndef MAX_DEPTH
#define MAX_DEPTH 4000  // nested eval/read/print calls allowed; lower it for sanitizer builds
#endif
const size_t LIMIT = 1 << 27;      // elements per array: 1 GB of doubles
int depth = 0;
const std::string* fun = nullptr;  // user function being run, for error messages
const char* prim = nullptr;        // primitive being run, for error messages
const std::string LAMBDA = "lambda";

[[noreturn]] void fail(const std::string& m) {  // prefixes "function > primitive: "
    std::string w = fun ? *fun : "";
    if (prim) w += (w.empty() ? "" : " > ") + std::string(prim);
    throw std::runtime_error(w.empty() ? m : w + ": " + m);
}
struct Guard {  // one per eval/read/print/load call: counts depth, restores the function name
    const std::string* saved = fun;
    Guard() { if (++depth > MAX_DEPTH) { depth--; fail("recursion too deep"); } }
    ~Guard() { depth--; fun = saved; }
};
void drop(const List* p) {  // frees a list without recursing: its sub-lists queue up instead
    static bool busy = false;
    dead.push_back(p);
    if (busy) return;
    busy = true;
    while (!dead.empty()) { const List* l = dead.back(); dead.pop_back(); delete l; }
    busy = false;
}
Val mk(List l) { return l.empty() ? Val{} : Val{Ptr(new List(std::move(l)), drop)}; }
Val vec(Array a) { return Val{std::make_shared<const Array>(std::move(a))}; }
Val num(double d) { return vec(Array(d, 1)); }
template <class T> bool is(const Val& x) { return std::holds_alternative<T>(x.v); }
bool truthy(const Val& x) {
    if (auto p = std::get_if<Ptr>(&x.v)) return bool(*p);
    if (auto a = std::get_if<Num>(&x.v)) { for (double d : **a) if (d == 0) return false; return (*a)->size() > 0; }
    return true;
}

// --------------------------------------------------------------- 2. printer
void print(const Val& x, std::ostream& o, bool raw = false) {  // raw: a string without its quotes
    Guard g;
    auto number = [&](double d) { char b[32]; snprintf(b, sizeof b, "%.15g", d); o << b; };
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) { o << "nil"; return; }
        o << '(';
        for (size_t i = 0; i < (*p)->size(); i++) { if (i) o << ' '; print((**p)[i], o); }
        o << ')';
    } else if (auto a = std::get_if<Num>(&x.v)) {
        const Array& v = **a;
        if (v.size() == 1) return number(v[0]);
        o << '[';
        for (size_t i = 0; i < v.size() && i < 100; i++) { if (i) o << ' '; number(v[i]); }
        o << (v.size() > 100 ? " ...]" : "]");
    } else if (auto s = std::get_if<std::string>(&x.v)) o << (raw ? "" : "\"") << *s << (raw ? "" : "\"");
    else if (auto y = std::get_if<Sym>(&x.v)) o << y->n;
    else o << '<' << std::get<Prim>(x.v).name << '>';
}
std::string show(const Val& x) { std::ostringstream o; print(x, o); return o.str(); }

// typed access: every type error in the language comes from these functions
template <class T> const T& as(const Val& x, const char* what) {
    if (auto p = std::get_if<T>(&x.v)) return *p;
    fail(std::string("expected ") + what + ", got " + show(x));
}
const Array& arr(const Val& x) { return *as<Num>(x, "a number"); }
double scalar(const Val& x) { if (arr(x).size() != 1) fail("expected a scalar, got " + show(x)); return arr(x)[0]; }
const std::string& str(const Val& x) { return as<std::string>(x, "a string"); }
const std::string& sym(const Val& x) { return as<Sym>(x, "a symbol").n; }
const List& lst(const Val& x) { static const List e; auto& p = as<Ptr>(x, "a list"); return p ? *p : e; }
const Val& arg(const List& a, size_t i) {
    if (i >= a.size()) fail("missing argument " + std::to_string(i + 1));
    return a[i];
}
size_t length(const Val& x) { return is<Ptr>(x) ? lst(x).size() : is<std::string>(x) ? str(x).size() : arr(x).size(); }
size_t index(const Val& x, size_t limit, size_t wrap = 0) {  // an integer in [0, limit); -k counts back from wrap; NaN fails
    double d = scalar(x);
    if (d < 0) d += double(wrap);
    if (!(d >= 0 && d < double(limit) && std::trunc(d) == d)) fail("index out of range: " + show(x));
    return size_t(d);
}

// ------------------------------------------------------- 3. scanner, reader
std::string scan(std::istream& in) {  // the next token, "" at end of input; a string token keeps its opening "
    std::string tok;
    for (int c = in.get(); c != EOF; c = in.get()) {
        if (!isspace(c) && !(c && strchr("\";()[]'", c))) { tok += char(c); continue; }
        if (!tok.empty()) { in.unget(); return tok; }  // the delimiter is the next token: leave it
        if (isspace(c)) continue;
        if (c == ';') { while ((c = in.get()) != EOF && c != '\n') {} continue; }
        if (c != '"') return std::string(1, c);
        for (c = in.get(); c != '"'; c = in.get()) {
            if (c == EOF) fail("unterminated string");
            if (c == '\\') { c = in.get(); if (c == 'n') c = '\n'; }
            tok += char(c);
        }
        return '"' + tok;
    }
    return tok;
}
Val read(std::istream& in, const std::string& t, bool toplevel = true) {  // the datum that starts with token t
    Guard g;
    if (t.empty()) fail("unexpected end of input");
    if (t == "(") {
        List l;
        for (std::string u = scan(in); u != ")"; u = scan(in)) l.push_back(read(in, u, false));
        if (!toplevel && !l.empty() && is<Sym>(l[0]) && sym(l[0]) == "defun") fail("defun inside another form");
        return mk(std::move(l));
    }
    if (t == "[") {  // array literal: scalars only
        std::vector<double> v;
        for (std::string u = scan(in); u != "]"; u = scan(in)) v.push_back(scalar(read(in, u, false)));
        return vec(Array(v.data(), v.size()));
    }
    if (t == ")" || t == "]") fail("unexpected " + t);
    if (t == "'") return mk(List{Val{Sym{"quote"}}, read(in, scan(in), false)});
    if (t[0] == '"') return Val{t.substr(1)};
    char* end;
    double d = strtod(t.c_str(), &end);
    if (*end == 0) return num(d);
    return t == "nil" ? Val{} : Val{Sym{t}};
}

// ------------------------------------------------------------- 4. evaluator
Frame bind(const Val& f, List& args) {  // f is (lambda (params) body...)
    if (!is<Ptr>(f) || lst(f).size() < 2 || !is<Sym>(lst(f)[0]) || sym(lst(f)[0]) != "lambda")
        fail("not a function: " + show(f));
    const List& ps = lst(lst(f)[1]);
    if (ps.size() != args.size()) fail("wrong number of arguments, expected " + show(lst(f)[1]));
    Frame fr;
    for (size_t i = 0; i < ps.size(); i++) fr.m[sym(ps[i])] = args[i];
    return fr;
}
Val run(const Prim& p, List& args) {  // a primitive call: arity checked here, named for errors
    prim = p.name;
    if (args.size() < size_t(p.lo) || (p.hi >= 0 && args.size() > size_t(p.hi)))
        fail(std::string("expected (") + p.name + (*p.sig ? " " : "") + p.sig + ")");
    Val r = p.f(args);
    prim = nullptr;
    return r;
}
Val eval(Val x, Frame* env) {
    static const std::string none;
    Guard g;
    Frame local;  // becomes the frame after a tail call
    for (;;) {    // each "continue" is a tail call: the loop replaces C++ recursion
        if (auto s = std::get_if<Sym>(&x.v)) {  // a local variable, else a global function
            auto it = env->m.find(s->n);
            if (it != env->m.end()) return it->second;
            it = G.find(s->n);
            if (it == G.end()) fail("unbound: " + s->n);
            return it->second;
        }
        if (!is<Ptr>(x) || !std::get<Ptr>(x.v)) return x;  // numbers, strings, primitives, nil
        Ptr keep = std::get<Ptr>(x.v);                     // keeps this form alive while x moves on
        const List& l = *keep;
        const std::string& h = is<Sym>(l[0]) ? sym(l[0]) : none;

        if (h == "quote") return arg(l, 1);
        if (h == "lambda") return x;
        if (h == "if") {
            if (truthy(eval(arg(l, 1), env))) x = arg(l, 2);
            else if (l.size() > 3) x = l[3];
            else return Val{};
            continue;
        }
        if (h == "progn") {
            if (l.size() == 1) return Val{};
            for (size_t i = 1; i + 1 < l.size(); i++) eval(l[i], env);
            x = l.back();
            continue;
        }
        if (h == "while") {
            while (truthy(eval(arg(l, 1), env))) for (size_t i = 2; i < l.size(); i++) eval(l[i], env);
            return Val{};
        }
        if (h == "setq") return env->m[sym(arg(l, 1))] = eval(arg(l, 2), env);
        if (h == "defun") {  // (defun name (params) body...) stores (lambda (params) body...)
            auto old = G.find(sym(arg(l, 1)));
            if (old != G.end() && !is<Ptr>(old->second)) fail("cannot redefine " + sym(l[1]));
            for (auto& p : lst(arg(l, 2))) sym(p);  // parameters must be symbols
            List f{Val{Sym{"lambda"}}};
            f.insert(f.end(), l.begin() + 2, l.end());
            G[sym(l[1])] = mk(f);
            return l[1];
        }
        if (h == "and" || h == "or") {  // stop at the first value that decides the result
            Val v = num(h == "and");
            for (size_t i = 1; i < l.size() && truthy(v) == (h == "and"); i++) v = eval(l[i], env);
            return v;
        }

        Val f = eval(l[0], env);  // an ordinary call: the head is an expression like any other
        List args;
        for (size_t i = 1; i < l.size(); i++) args.push_back(eval(l[i], env));
        if (auto p = std::get_if<Prim>(&f.v)) return run(*p, args);
        auto name = G.find(h);
        fun = name == G.end() ? &LAMBDA : &name->first;
        local = bind(f, args);  // tail call: replace the frame and loop
        env = &local;
        const List& b = lst(f);
        if (b.size() < 3) return Val{};
        for (size_t i = 2; i + 1 < b.size(); i++) eval(b[i], env);
        x = b.back();
    }
}
Val call(const Val& f, List& args) {  // f applied to evaluated arguments: used by apply and build
    if (auto p = std::get_if<Prim>(&f.v)) return run(*p, args);
    Guard g;
    const char* saved = prim;
    fun = &LAMBDA; prim = nullptr;
    Frame fr = bind(f, args);
    Val r;
    for (size_t i = 2; i < lst(f).size(); i++) r = eval(lst(f)[i], &fr);
    prim = saved;
    return r;
}

// ------------------------------------------------------------ 5. load, repl
Val load(std::istream& in, const std::string& name) {  // read and evaluate every form; the last value
    Guard g;
    fun = nullptr;
    Val v;
    std::streamoff at = 0;  // where the current form starts, for the line number of an error
    try {
        for (std::string t; !(t = scan(in)).empty();) { at = in.tellg(); prim = nullptr; v = eval(read(in, t), &top); }
    } catch (std::exception& e) {  // the reader keeps no line count: count the newlines before the form
        in.clear(); in.seekg(0);
        int line = 1;
        for (char c; (at < 0 || at-- > 0) && in.get(c);) line += c == '\n';
        prim = nullptr;
        throw std::runtime_error(name + ":" + std::to_string(line) + ": " + e.what());
    }
    return v;
}
void repl() {  // print (eval (read))
    for (;;) {
        std::cout << "> " << std::flush;
        try {
            std::string t = scan(std::cin);
            if (t.empty()) break;
            print(eval(read(std::cin, t), &top), std::cout);
            std::cout << '\n';
        } catch (std::exception& e) {
            std::cout << "error: " << e.what() << '\n';
            prim = nullptr; fun = nullptr;
            std::cin.ignore(1 << 30, '\n');  // after an error the rest of the line is dropped
        }
    }
}

// ------------------------------------------------------------ 6. array library (from Vuza)
template <class Op, class R> R broadcast(const Array& x, const Array& y) {
    if (x.size() == y.size()) return Op()(x, y);
    if (x.size() == 1) return Op()(x[0], y);
    if (y.size() == 1) return Op()(x, y[0]);
    fail("incompatible sizes");
}
template <class Op, int Unit> Val arith(List& a) {  // (+ a b c ...); (- x) is (- Unit x): 0 for + -, 1 for * /
    if (a.size() == 1) return vec(broadcast<Op, Array>(Array(double(Unit), 1), arr(a[0])));
    Array r = broadcast<Op, Array>(arr(a[0]), arr(a[1]));
    for (size_t i = 2; i < a.size(); i++) r = broadcast<Op, Array>(r, arr(a[i]));
    return vec(std::move(r));
}
template <class Op> Val compare(List& a) {  // elementwise, 1 or 0
    std::valarray<bool> mask = broadcast<Op, std::valarray<bool>>(arr(a[0]), arr(a[1]));
    Array r(0.0, mask.size());
    r[mask] = 1.0;
    return vec(std::move(r));
}
template <double (*F)(double)> Val unary(List& a) { return vec(Array(arr(a[0]).apply(F))); }
struct Pow { template <class X, class Y> Array operator()(const X& x, const Y& y) const { return std::pow(x, y); } };
Val range(List& a) {  // (range start? end step?), end excluded
    double start = a.size() > 1 ? scalar(a[0]) : 0, end = scalar(a[a.size() > 1]), step = a.size() > 2 ? scalar(a[2]) : 1;
    double n = std::ceil((end - start) / step);
    if (!std::isfinite(step) || !(n <= double(LIMIT))) fail("invalid range");  // n is nan or inf for a zero step or infinite bounds
    Array r(size_t(std::max(n, 0.0)));
    for (size_t k = 0; k < r.size(); k++) r[k] = std::fma(double(k), step, start);
    return vec(std::move(r));
}
Val build(List& a) {  // (build n f): (f 0) .. (f n-1); an array if all are scalars, else a list
    List r(index(a[0], LIMIT + 1));
    for (size_t i = 0; i < r.size(); i++) { List one{num(double(i))}; r[i] = call(a[1], one); }
    if (!std::all_of(r.begin(), r.end(), [](const Val& x) { return is<Num>(x) && arr(x).size() == 1; })) return mk(std::move(r));
    Array x(r.size());
    for (size_t i = 0; i < r.size(); i++) x[i] = arr(r[i])[0];
    return vec(std::move(x));
}
Val slice(List& a) {  // (slice x start end step?), end excluded: arrays, lists, strings
    size_t n = length(a[0]), s = index(a[1], n + 1, n), e = index(a[2], n + 1, n), step = a.size() == 4 ? index(a[3], n + 1) : 1;
    if (e < s || step == 0) fail("invalid slice");
    if (is<Num>(a[0])) return vec(Array(arr(a[0])[std::slice(s, (e - s + step - 1) / step, step)]));
    List l; std::string t;
    for (size_t i = s; i < e; i += step) is<Ptr>(a[0]) ? l.push_back(lst(a[0])[i]) : t.push_back(str(a[0])[i]);
    return is<Ptr>(a[0]) ? mk(std::move(l)) : Val{t};
}
Val cat(List& a) {  // (cat x y): arrays, lists or strings
    if (is<std::string>(a[0])) return Val{str(a[0]) + str(a[1])};
    if (is<Ptr>(a[0])) { List r = lst(a[0]); r.insert(r.end(), lst(a[1]).begin(), lst(a[1]).end()); return mk(std::move(r)); }
    const Array &x = arr(a[0]), &y = arr(a[1]);
    Array r(x.size() + y.size());
    r[std::slice(0, x.size(), 1)] = x;
    r[std::slice(x.size(), y.size(), 1)] = y;
    return vec(std::move(r));
}
Val ref(List& a) {  // (ref x i): an element of an array, a list or a string; -1 is the last
    size_t i = index(a[1], length(a[0]), length(a[0]));
    if (is<Ptr>(a[0])) return lst(a[0])[i];
    if (is<std::string>(a[0])) return Val{std::string(1, str(a[0])[i])};
    return num(arr(a[0])[i]);
}
Val array2list(List& a) { List r; for (double d : arr(a[0])) r.push_back(num(d)); return mk(std::move(r)); }
Val list2array(List& a) {  // the list must hold scalars
    std::vector<double> v;
    for (auto& x : lst(a[0])) v.push_back(scalar(x));
    return vec(Array(v.data(), v.size()));
}
Val some(const Array& x) { if (!x.size()) fail("empty array"); return Val{}; }
bool same(const Val& a, const Val& b) {  // structural; primitives by identity
    Guard g;
    if (a.v.index() != b.v.index()) return false;
    if (is<Num>(a)) { const Array &x = arr(a), &y = arr(b); return x.size() == y.size() && (x.size() == 0 || (x == y).min()); }
    if (is<Ptr>(a)) { const List &x = lst(a), &y = lst(b); return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), same); }
    return a.v == b.v;
}

// ------------------------------------------------------------ 7. primitives
#define P(name, sig, ...) Prim{name, sig, [](List& a) -> Val { __VA_ARGS__ }}
#define U(name, f) Prim{name, "x", unary<f>}
#define C(name, op) Prim{name, "x y", compare<op>}
Prim prims[] = {
    Prim{"+", "x ...", arith<std::plus<>, 0>}, Prim{"-", "x ...", arith<std::minus<>, 0>},
    Prim{"*", "x ...", arith<std::multiplies<>, 1>}, Prim{"/", "x ...", arith<std::divides<>, 1>}, Prim{"pow", "x y", arith<Pow, 1>},
    C("<", std::less<>), C("<=", std::less_equal<>), C("=", std::equal_to<>),
    C(">", std::greater<>), C(">=", std::greater_equal<>), C("!=", std::not_equal_to<>),
    U("abs", std::fabs), U("sqrt", std::sqrt), U("exp", std::exp), U("log", std::log), U("floor", std::floor),
    U("sin", std::sin), U("cos", std::cos), U("tan", std::tan), U("atan", std::atan),
    Prim{"range", "start? end step?", range}, Prim{"build", "n f", build}, Prim{"slice", "x start end step?", slice},
    Prim{"cat", "x y", cat}, Prim{"ref", "x i", ref}, Prim{"array->list", "x", array2list}, Prim{"list->array", "l", list2array},
    P("sum", "x", return num(arr(a[0]).size() ? arr(a[0]).sum() : 0);),
    P("max", "x", some(arr(a[0])); return num(arr(a[0]).max());),
    P("min", "x", some(arr(a[0])); return num(arr(a[0]).min());),
    P("len", "x", return num(double(length(a[0])));),
    P("list", "...", return mk(a);),
    P("equal", "a b", return num(same(a[0], a[1]));),
    P("type-of", "x", static const char* n[] = {"list", "number", "string", "symbol", "primitive"};
                      return Val{Sym{n[a[0].v.index()]}};),
    P("apply", "f list", List r = lst(a[1]); return call(a[0], r);),
    P("princ", "x", print(a[0], std::cout, true); return a[0];),
    P("load", "file", std::ifstream f(str(a[0])); if (!f) fail("cannot open " + str(a[0])); return load(f, str(a[0]));),
    P("help", "name?", for (auto& [k, v] : G) if (a.empty() || (is<Sym>(a[0]) && sym(a[0]) == k)) {  // call templates, from the declarations
                           std::cout << '(' << k;
                           if (auto p = std::get_if<Prim>(&v.v)) std::cout << (*p->sig ? " " : "") << p->sig;
                           else for (auto& q : lst(lst(v)[1])) std::cout << ' ' << sym(q);
                           std::cout << ")\n"; }
                       return Val{};),
};

// --------------------------------------------------------------- 8. prelude
const char* prelude = R"lisp(
(defun not (x) (if x 0 1))
(defun null (x) (if x 0 1))
(defun numberp (x) (equal (type-of x) 'number))
(defun stringp (x) (equal (type-of x) 'string))
(defun symbolp (x) (equal (type-of x) 'symbol))
(defun listp (x) (equal (type-of x) 'list))
(defun mod (x y) (- x (* y (floor (/ x y)))))
(defun print (x) (princ x) (princ "\n") x)
(defun cons (x l) (cat (list x) l))
(defun first (l) (if (< (len l) 1) nil (ref l 0)))
(defun rest (l) (if (< (len l) 2) nil (slice l 1 (len l))))

(defun reverse (l)
  (setq r nil) (setq i 0)
  (while (< i (len l))
    (setq r (cons (ref l i) r))
    (setq i (+ i 1)))
  r)

(defun mapcar (f l)
  (setq r nil) (setq i 0)
  (while (< i (len l))
    (setq r (cat r (list (f (ref l i)))))
    (setq i (+ i 1)))
  r)

(defun assoc (key l)
  (setq r nil) (setq i 0)
  (while (and (not r) (< i (len l)))
    (if (and (listp (ref l i)) (equal (first (ref l i)) key)) (setq r (ref l i)))
    (setq i (+ i 1)))
  r)

(defun merge (a b f)
  (setq r nil) (setq i 0) (setq j 0)
  (while (and (< i (len a)) (< j (len b)))
    (if (f (ref b j) (ref a i))
        (progn (setq r (cat r (list (ref b j)))) (setq j (+ j 1)))
        (progn (setq r (cat r (list (ref a i)))) (setq i (+ i 1)))))
  (cat r (cat (slice a i (len a)) (slice b j (len b)))))

(defun sort (l f)
  (if (< (len l) 2)
      l
      (merge (sort (slice l 0 (floor (/ (len l) 2))) f)
             (sort (slice l (floor (/ (len l) 2)) (len l)) f)
             f)))
)lisp";

int main(int argc, char** argv) {
    for (auto& p : prims) {  // arity from the signature
        std::istringstream in(p.sig);
        for (std::string t; in >> t;) { if (t == "...") p.hi = -1; else { p.lo += t.back() != '?'; if (p.hi >= 0) p.hi++; } }
        G[p.name] = Val{p};
    }
    try {
        std::istringstream pre(prelude);
        load(pre, "prelude");
        for (int i = 1; i < argc; i++) {
            std::ifstream f(argv[i]);
            if (!f) fail(std::string("cannot open ") + argv[i]);
            load(f, argv[i]);
        }
    } catch (std::exception& e) { std::cout << "error: " << e.what() << '\n'; return 1; }
    if (argc == 1) repl();
}
