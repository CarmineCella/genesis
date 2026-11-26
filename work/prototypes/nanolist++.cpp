// nanolispplus.cpp -- a small Lisp core meant to be rebuilt from memory.
//
// Nine special forms (quote lambda if progn while setq defun and or),
// 17 primitives, four value types (number, string, symbol, immutable list).
// Global functions, local-only variables, non-capturing lambda, tail calls.
// Everything else is Lisp, in the prelude at the bottom.
//
// Build:  c++ -std=c++17 -O2 -o nanolispplus nanolispplus.cpp
// Run:    ./nanolispplus            (REPL)
//         ./nanolispplus file.lisp  (run a file)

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
#include <variant>
#include <vector>

// ---------------------------------------------------------------- 1. values
struct Val;
using List = std::vector<Val>;
using Ptr = std::shared_ptr<const List>;
struct Sym { std::string n; bool operator==(const Sym& o) const { return n == o.n; } };
struct Val { std::variant<Ptr, double, std::string, Sym> v; };  // null Ptr = nil = empty list = false
using Frame = std::map<std::string, Val>;                       // one function call's variables
using Prim = Val (*)(List&);
struct Eof {};                                                  // the reader ran out of input

std::map<std::string, Val> defs;  // user functions: name -> (lambda (params) body...)
Frame top;                        // variables of the top level
const Val T{Sym{"t"}};

// safety and diagnostics: no new ideas here, nothing in this block needs memorising
#ifndef MAX_DEPTH
#define MAX_DEPTH 4000  // nested eval/read/print calls allowed; lower it for sanitizer builds
#endif
int depth = 0;
const std::string* fun = nullptr;  // user function being run, for error messages
std::string prim;                  // primitive being run, for error messages
const std::string LAMBDA = "lambda";

[[noreturn]] void fail(const std::string& m) {  // prefixes "function > primitive: "
    std::string w = fun ? *fun : "";
    if (!prim.empty()) w += (w.empty() ? "" : " > ") + prim;
    throw std::runtime_error(w.empty() ? m : w + ": " + m);
}
struct Guard {  // one per eval/read/print call: counts depth, restores the function name
    const std::string* saved = fun;
    Guard() { if (++depth > MAX_DEPTH) { depth--; fail("recursion too deep"); } }
    ~Guard() { depth--; fun = saved; }
};
void drop(const List* p) {  // frees a list without recursing: its sub-lists queue up instead
    static auto& q = *new std::vector<const List*>;
    static bool busy = false;
    q.push_back(p);
    if (busy) return;
    busy = true;
    while (!q.empty()) { const List* l = q.back(); q.pop_back(); delete l; }
    busy = false;
}
Val mk(List l) { return l.empty() ? Val{} : Val{Ptr(new List(std::move(l)), drop)}; }
bool isList(const Val& x) { return std::holds_alternative<Ptr>(x.v); }
bool isStr(const Val& x) { return std::holds_alternative<std::string>(x.v); }
bool isSym(const Val& x) { return std::holds_alternative<Sym>(x.v); }
bool truthy(const Val& x) { return !isList(x) || std::get<Ptr>(x.v); }

// --------------------------------------------------------------- 2. printer
void print(const Val& x, std::ostream& o) {
    Guard g;
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) { o << "nil"; return; }
        o << '(';
        for (size_t i = 0; i < (*p)->size(); i++) { if (i) o << ' '; print((**p)[i], o); }
        o << ')';
    } else if (auto d = std::get_if<double>(&x.v)) {
        char b[32]; snprintf(b, sizeof b, "%.10g", *d); o << b;
    } else o << (isStr(x) ? std::get<std::string>(x.v) : std::get<Sym>(x.v).n);
}
std::string show(const Val& x) { std::ostringstream o; print(x, o); return o.str(); }

// typed access: every type error in the language comes from these five functions
template <class T> const T& as(const Val& x, const char* what) {
    if (auto p = std::get_if<T>(&x.v)) return *p;
    fail(std::string("expected ") + what + ", got " + show(x));
}
double num(const Val& x) { return as<double>(x, "a number"); }
const std::string& str(const Val& x) { return as<std::string>(x, "a string"); }
const std::string& sym(const Val& x) { return as<Sym>(x, "a symbol").n; }
const List& lst(const Val& x) { static const List e; auto& p = as<Ptr>(x, "a list"); return p ? *p : e; }
const Val& arg(const List& a, size_t i) {
    if (i >= a.size()) fail("missing argument " + std::to_string(i + 1));
    return a[i];
}

// ---------------------------------------------------------------- 3. reader
void skip(const std::string& s, size_t& i) {  // blanks and ; comments
    for (;;) {
        while (i < s.size() && isspace((unsigned char)s[i])) i++;
        if (i < s.size() && s[i] == ';') while (i < s.size() && s[i] != '\n') i++;
        else return;
    }
}
Val read(const std::string& s, size_t& i) {
    Guard g;
    skip(s, i);
    if (i >= s.size()) throw Eof{};
    char c = s[i++];
    if (c == '(') {
        List l;
        for (;;) {
            skip(s, i);
            if (i >= s.size()) throw Eof{};
            if (s[i] == ')') { i++; return mk(std::move(l)); }
            l.push_back(read(s, i));
        }
    }
    if (c == ')') fail("unexpected )");
    if (c == '\'') return mk(List{Val{Sym{"quote"}}, read(s, i)});
    if (c == '"') {
        std::string t;
        for (; i < s.size() && s[i] != '"'; i++) {
            if (s[i] == '\\' && i + 1 < s.size()) { i++; t += s[i] == 'n' ? '\n' : s[i]; }
            else t += s[i];
        }
        if (i++ >= s.size()) throw Eof{};
        return Val{t};
    }
    size_t b = i - 1;
    while (i < s.size() && !isspace((unsigned char)s[i]) && !strchr("()\";", s[i])) i++;
    std::string t = s.substr(b, i - b);
    char* end;
    double d = strtod(t.c_str(), &end);
    if (*end == 0) return Val{d};
    return t == "nil" ? Val{} : Val{Sym{t}};
}

// ------------------------------------------------------------ 4. primitives
Val eval(Val x, Frame* env);
Val call(const Val& f, List& args);
void repl(std::istream& in, const std::string& file);

#define A(i) arg(a, i)
#define P(name, ...) {name, [](List& a) -> Val { __VA_ARGS__ }}
#define FOLD(name, op, unit) P(name, double r = num(A(0)); if (a.size() == 1) return Val{unit op r}; \
    for (size_t i = 1; i < a.size(); i++) r = r op num(a[i]); return Val{r};)

std::map<std::string, Prim> prims = {
    FOLD("+", +, 0), FOLD("-", -, 0), FOLD("*", *, 1), FOLD("/", /, 1),
    P("floor", return Val{std::floor(num(A(0)))};),
    P("<", return num(A(0)) < num(A(1)) ? T : Val{};),
    P("eq", return A(0).v == A(1).v ? T : Val{};),  // atoms by value, lists by identity
    P("type-of", static const char* n[] = {"list", "number", "string", "symbol"};
                 return Val{Sym{n[A(0).v.index()]}};),
    P("list", return mk(a);),
    P("length", return Val{double(isStr(A(0)) ? str(a[0]).size() : lst(a[0]).size())};),
    P("nth", double n = num(A(0)); const List& l = lst(A(1));
             return n >= 0 && n < l.size() ? l[size_t(n)] : Val{};),
    P("append", if (!a.empty() && isStr(a[0])) { std::string r; for (auto& x : a) r += str(x); return Val{r}; }
                List r; for (auto& x : a) r.insert(r.end(), lst(x).begin(), lst(x).end()); return mk(r);),
    P("subseq", bool s = isStr(A(0)); double n = s ? str(a[0]).size() : lst(a[0]).size();
                double b = num(A(1)), e = a.size() > 2 ? num(a[2]) : n;
                if (b < 0 || b > e || e > n) fail("subseq: range out of bounds");
                if (s) return Val{str(a[0]).substr(size_t(b), size_t(e - b))};
                return mk(List(lst(a[0]).begin() + size_t(b), lst(a[0]).begin() + size_t(e)));),
    P("funcall", Val f = A(0); List r(a.begin() + 1, a.end()); return call(f, r);),
    P("apply", List r = lst(A(1)); return call(A(0), r);),
    P("princ", print(A(0), std::cout); return a[0];),
    P("load", std::ifstream f(str(A(0))); if (!f) fail("cannot open " + str(a[0])); repl(f, str(a[0])); return T;),
};

// ------------------------------------------------------------- 5. evaluator
Val fn(const Val& f, Prim& p) {  // what f calls: a lambda list (returned) or a primitive (in p)
    p = nullptr;
    if (!isSym(f)) return f;
    auto d = defs.find(sym(f));
    if (d != defs.end()) return d->second;
    auto q = prims.find(sym(f));
    if (q == prims.end()) fail("undefined function: " + sym(f));
    p = q->second;
    return Val{};
}
Frame bind(const Val& f, List& args) {  // f is (lambda (params) body...)
    if (!isList(f) || lst(f).size() < 2 || !isSym(lst(f)[0]) || sym(lst(f)[0]) != "lambda")
        fail("not a function: " + show(f));
    const List& ps = lst(lst(f)[1]);
    if (ps.size() != args.size()) fail("wrong number of arguments, expected " + show(lst(f)[1]));
    Frame fr;
    for (size_t i = 0; i < ps.size(); i++) fr[sym(ps[i])] = args[i];
    return fr;
}
Val run(const std::string& name, Prim p, List& args) {  // a primitive call, named for errors
    prim = name;
    Val r = p(args);
    prim.clear();
    return r;
}
Val call(const Val& f0, List& args) {  // used by funcall and apply
    Prim p;
    Val f = fn(f0, p), r;
    if (p) return run(sym(f0), p, args);
    Guard g;
    fun = isSym(f0) ? &defs.find(sym(f0))->first : &LAMBDA;
    prim.clear();
    Frame fr = bind(f, args);
    for (size_t i = 2; i < lst(f).size(); i++) r = eval(lst(f)[i], &fr);
    return r;
}

Val eval(Val x, Frame* env) {
    Guard g;
    Frame local;  // becomes the frame after a tail call
    for (;;) {    // each "continue" is a tail call: the loop replaces C++ recursion
        if (isSym(x)) {
            if (sym(x) == "t") return x;
            auto it = env->find(sym(x));
            if (it == env->end()) fail("unbound variable: " + sym(x));
            return it->second;
        }
        if (!isList(x) || !truthy(x)) return x;  // numbers, strings, nil
        Ptr keep = std::get<Ptr>(x.v);           // keeps this form alive while x moves on
        const List& l = *keep;
        std::string h = isSym(l[0]) ? sym(l[0]) : "";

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
        if (h == "setq") return (*env)[sym(arg(l, 1))] = eval(arg(l, 2), env);
        if (h == "defun") {  // (defun name (params) body...) stores (lambda (params) body...)
            List f{Val{Sym{"lambda"}}};
            f.insert(f.end(), &arg(l, 2), l.data() + l.size());
            defs[sym(l[1])] = mk(f);
            return l[1];
        }
        if (h == "and" || h == "or") {  // stop at the first value that decides the result
            Val v = h == "and" ? T : Val{};
            for (size_t i = 1; i < l.size() && truthy(v) == (h == "and"); i++) v = eval(l[i], env);
            return v;
        }

        Prim p;  // an ordinary call: find the function, evaluate the arguments, apply
        Val f = fn(l[0], p);
        List args;
        for (size_t i = 1; i < l.size(); i++) args.push_back(eval(l[i], env));
        if (p) return run(h, p, args);
        fun = h.empty() ? &LAMBDA : &defs.find(h)->first;
        local = bind(f, args);  // tail call: replace the frame and loop
        env = &local;
        const List& b = lst(f);
        if (b.size() < 3) return Val{};
        for (size_t i = 2; i + 1 < b.size(); i++) eval(b[i], env);
        x = b.back();
    }
}

// ------------------------------------------------------------------ 6. repl
void repl(std::istream& in, const std::string& file) {  // file "" is the interactive prompt
    bool echo = file.empty();
    std::string buf, line;
    int nread = 0;
    while (echo && std::cout << (buf.empty() ? "> " : "  ") << std::flush, std::getline(in, line)) {
        buf += line + '\n';
        nread++;
        size_t i = 0, done = 0;
        try {
            for (;;) {
                skip(buf, i); done = i;
                prim.clear(); fun = nullptr;
                Val v = eval(read(buf, i), &top);
                if (echo) { print(v, std::cout); std::cout << '\n'; }
            }
        }
        catch (Eof&) { buf.erase(0, done); }  // nothing left, or an incomplete form: keep reading
        catch (std::exception& e) {           // in a file, say where the failing form starts
            if (!echo) std::cout << file << ':' << nread - std::count(buf.begin() + done, buf.end(), '\n') + 1 << ": ";
            std::cout << "error: " << e.what() << '\n';
            prim.clear(); buf.clear();
        }
    }
}

// --------------------------------------------------------------- 7. prelude
const char* prelude = R"lisp(
(defun not (x) (if x nil t))
(defun null (x) (if x nil t))
(defun = (a b) (eq a b))
(defun /= (a b) (not (eq a b)))
(defun > (a b) (< b a))
(defun <= (a b) (not (< b a)))
(defun >= (a b) (not (< a b)))
(defun abs (x) (if (< x 0) (- x) x))
(defun min (a b) (if (< b a) b a))
(defun max (a b) (if (< a b) b a))
(defun mod (x y) (- x (* y (floor (/ x y)))))
(defun numberp (x) (eq (type-of x) 'number))
(defun stringp (x) (eq (type-of x) 'string))
(defun symbolp (x) (or (eq (type-of x) 'symbol) (not x)))
(defun listp (x) (eq (type-of x) 'list))
(defun string= (a b) (eq a b))
(defun print (x) (princ x) (princ "\n") x)
(defun terpri () (princ "\n") nil)
(defun cons (x l) (append (list x) l))
(defun first (l) (nth 0 l))
(defun rest (l) (if (< (length l) 2) nil (subseq l 1)))

(defun equal (a b)
  (if (and (listp a) (listp b) a b)
      (progn
        (setq i 0)
        (setq ok (= (length a) (length b)))
        (while (and ok (< i (length a)))
          (setq ok (equal (nth i a) (nth i b)))
          (setq i (+ i 1)))
        ok)
      (eq a b)))

(defun reverse (l)
  (setq r nil) (setq i 0)
  (while (< i (length l))
    (setq r (cons (nth i l) r))
    (setq i (+ i 1)))
  r)

(defun mapcar (f l)
  (setq r nil) (setq i 0)
  (while (< i (length l))
    (setq r (append r (list (funcall f (nth i l)))))
    (setq i (+ i 1)))
  r)

(defun assoc (key l)
  (setq r nil) (setq i 0)
  (while (and (not r) (< i (length l)))
    (if (and (listp (nth i l)) (equal (first (nth i l)) key)) (setq r (nth i l)))
    (setq i (+ i 1)))
  r)

(defun merge (a b f)
  (setq r nil) (setq i 0) (setq j 0)
  (while (and (< i (length a)) (< j (length b)))
    (if (funcall f (nth j b) (nth i a))
        (progn (setq r (append r (list (nth j b)))) (setq j (+ j 1)))
        (progn (setq r (append r (list (nth i a)))) (setq i (+ i 1)))))
  (append r (subseq a i) (subseq b j)))

(defun sort (l f)
  (if (< (length l) 2)
      l
      (merge (sort (subseq l 0 (floor (/ (length l) 2))) f)
             (sort (subseq l (floor (/ (length l) 2))) f)
             f)))
)lisp";

int main(int argc, char** argv) {
    std::istringstream pre(prelude);
    repl(pre, "prelude");
    if (argc > 1) { std::ifstream f(argv[1]); repl(f, argv[1]); }
    else repl(std::cin, "");
}
