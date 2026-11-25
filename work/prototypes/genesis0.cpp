// genesis0.cpp -- a sketch of the Genesis core, derived from nanolispplus_v2.
//
// Nine special forms (quote lambda if progn while setq defun and or), 16 primitives,
// five value types (list, number, string, symbol, primitive). A lambda is a list.
// Functions are global and are ordinary values; a function body sees only its own
// arguments and locals. defun is legal only as a top-level form (checked by the reader).
//
// Build:  c++ -std=c++17 -O2 -o genesis0 genesis0.cpp
// Run:    ./genesis0            (REPL)
//         ./genesis0 file.lisp  (run a file)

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
struct Sym {
    std::string n;
    bool operator==(const Sym& o) const {
        return n == o.n;
    }
};
struct Prim {
    const char* name;
    int n;
    Val (*f)(List&);
    bool operator==(const Prim& o) const {
        return f == o.f;
    }
};
struct Val {
    std::variant<Ptr, double, std::string, Sym, Prim> v;
};  // null Ptr = nil = empty list = false
using Frame = std::map<std::string, Val>;                             // one function call's variables
struct Eof {};                                                        // the reader ran out of input

std::vector<const List*> dead;  // lists waiting to be freed; declared first, so destroyed last
std::map<std::string, Val> G;   // the only globals: functions, name -> primitive or (lambda (params) body...)
Frame top;                      // variables of the top level
const Val T{Sym{"t"}};

// safety: depth guard, error context, iterative free
#ifndef MAX_DEPTH
#define MAX_DEPTH 4000  // nested eval/read/print calls allowed; lower it for sanitizer builds
#endif
int depth = 0;
const std::string* fun = nullptr;  // user function being run, for error messages
const char* prim = nullptr;        // primitive being run, for error messages
const std::string LAMBDA = "lambda";

[[noreturn]] void fail(const std::string& m) {  // prefixes "function > primitive: "
    std::string w = fun ? *fun : "";
    if (prim) w += (w.empty() ? "" : " > ") + std::string(prim);
    throw std::runtime_error(w.empty() ? m : w + ": " + m);
}
struct Guard {  // one per eval/read/print call: counts depth, restores the function name
    const std::string* saved = fun;
    Guard() {
        if (++depth > MAX_DEPTH) {
            depth--;
            fail("recursion too deep");
        }
    }
    ~Guard() {
        depth--;
        fun = saved;
    }
};
void drop(const List* p) {  // frees a list without recursing: its sub-lists queue up instead
    static bool busy = false;
    dead.push_back(p);
    if (busy) return;
    busy = true;
    while (!dead.empty()) {
        const List* l = dead.back();
        dead.pop_back();
        delete l;
    }
    busy = false;
}
Val mk(List l) {
    return l.empty() ? Val{} :
           Val{Ptr(new List(std::move(l)), drop)};
}
template <class T> bool is(const Val& x) {
    return std::holds_alternative<T>(x.v);
}
bool truthy(const Val& x) {
    return !is<Ptr>(x) || std::get<Ptr>(x.v);
}

// --------------------------------------------------------------- 2. printer
void print(const Val& x, std::ostream& o, bool raw = false) {  // raw: a string without its quotes
    Guard g;
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) {
            o << "nil";
            return;
        }
        o << '(';
        for (size_t i = 0; i < (*p)->size(); i++) {
            if (i) o << ' ';
            print((**p)[i], o);
        }
        o << ')';
    } else if (auto d = std::get_if<double>(&x.v)) {
        char b[32];
        snprintf(b, sizeof b, "%.15g", *d);
        o << b;
    } else if (auto s = std::get_if<std::string>(&x.v)) o << (raw ? "" : "\"") << *s << (raw ? "" : "\"");
    else if (auto y = std::get_if<Sym>(&x.v)) o << y->n;
    else o << "<" << std::get<Prim>(x.v).name << ">";
}
std::string show(const Val& x) {
    std::ostringstream o;
    print(x, o);
    return o.str();
}

// typed access: every type error in the language comes from these functions
template <class T> const T& as(const Val& x, const char* what) {
    if (auto p = std::get_if<T>(&x.v)) return *p;
    fail(std::string("expected ") + what + ", got " + show(x));
}
double num(const Val& x) {
    return as<double>(x, "a number");
}
const std::string& str(const Val& x) {
    return as<std::string>(x, "a string");
}
const std::string& sym(const Val& x) {
    return as<Sym>(x, "a symbol").n;
}
const List& lst(const Val& x) {
    static const List e;
    auto& p = as<Ptr>(x, "a list");
    return p ? *p : e;
}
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
Val read(const std::string& s, size_t& i, bool toplevel = true) {
    Guard g;
    skip(s, i);
    if (i >= s.size()) throw Eof{};
    char c = s[i++];
    if (c == '(') {
        List l;
        for (;;) {
            skip(s, i);
            if (i >= s.size()) throw Eof{};
            if (s[i] == ')') break;
            l.push_back(read(s, i, false));
        }
        i++;
        if (!toplevel && !l.empty() && is<Sym>(l[0]) && sym(l[0]) == "defun") fail("defun inside another form");
        return mk(std::move(l));
    }
    if (c == ')') fail("unexpected )");
    if (c == '\'') return mk(List{Val{Sym{"quote"}}, read(s, i, false)});
    if (c == '"') {
        std::string t;
        for (; i < s.size() && s[i] != '"'; i++) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                i++;
                t += s[i] == 'n' ? '\n' : s[i];
            } else t += s[i];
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
    return t == "nil" ? Val{} :
           Val{Sym{t}};
}

// ------------------------------------------------------------ 4. primitives
Val eval(Val x, Frame* env);
Val call(const Val& f, List& args);
void repl(std::istream& in, const std::string& file);
int loading = 0;  // nested (load ...) calls

#define P(name, n, ...) Prim{name, n, [](List& a) -> Val { __VA_ARGS__ }}
#define FOLD(name, op, unit) P(name, -1, double r = num(arg(a, 0)); if (a.size() == 1) return Val{unit op r}; \
    for (size_t i = 1; i < a.size(); i++) r = r op num(a[i]); return Val{r};)

const Prim prims[] = {  // name, number of arguments (-1: the primitive checks), body
    FOLD("+", +, 0), FOLD("-", -, 0), FOLD("*", *, 1), FOLD("/", /, 1),
    P("floor", 1, return Val{std::floor(num(a[0]))};),
    P("<", 2, return num(a[0]) < num(a[1]) ? T : Val{};),
    P("eq", 2, return a[0].v == a[1].v ? T : Val{};),  // atoms by value, lists by identity
    P("type-of", 1, static const char* n[] = {"list", "number", "string", "symbol", "primitive"};
      return Val{Sym{n[a[0].v.index()]}};),
    P("list", -1, return mk(a);),
    P("length", 1, return Val{double(is<std::string>(a[0]) ? str(a[0]).size() : lst(a[0]).size())};),
    P("nth", 2, double n = num(a[0]); const List& l = lst(a[1]);
      return n >= 0 && n < l.size() ? l[size_t(n)] : Val{};),
    P("append", -1, if (!a.empty() && is<std::string>(a[0])) {
    std::string r;
    for (auto& x : a) r += str(x);
        return Val{r};
    }
    List r; for (auto& x : a) r.insert(r.end(), lst(x).begin(), lst(x).end()); return mk(r);),
        P("subseq", -1, bool s = is<std::string>(arg(a, 0)); double n = s ? str(a[0]).size() : lst(a[0]).size();
          double b = num(arg(a, 1)), e = a.size() > 2 ? num(a[2]) : n;
          if (!(b >= 0 && b <= e && e <= n)) fail("range out of bounds");  // written so that NaN fails
          if (s) return Val{str(a[0]).substr(size_t(b), size_t(e) - size_t(b))};
              return mk(List(lst(a[0]).begin() + size_t(b), lst(a[0]).begin() + size_t(e)));),
                P("apply", 2, List r = lst(a[1]); return call(a[0], r);),
                P("princ", 1, print(a[0], std::cout, true); return a[0];),
                P("load", 1, std::ifstream f(str(a[0])); if (!f) fail("cannot open " + str(a[0]));
                  if (loading > 32) fail("load nested too deep");
                      loading++; repl(f, str(a[0])); loading--; return T;),
                    };

// ------------------------------------------------------------- 5. evaluator
Frame bind(const Val& f, List& args) {  // f is (lambda (params) body...)
    if (!is<Ptr>(f) || lst(f).size() < 2 || !is<Sym>(lst(f)[0]) || sym(lst(f)[0]) != "lambda")
        fail("not a function: " + show(f));
    const List& ps = lst(lst(f)[1]);
    if (ps.size() != args.size()) fail("wrong number of arguments, expected " + show(lst(f)[1]));
    Frame fr;
    for (size_t i = 0; i < ps.size(); i++) fr[sym(ps[i])] = args[i];
    return fr;
}
Val run(const Prim& p, List& args) {  // a primitive call: arity checked here, named for errors
    prim = p.name;
    if (p.n >= 0 && args.size() != size_t(p.n)) fail("expected " + std::to_string(p.n) + " argument(s)");
    Val r = p.f(args);
    prim = nullptr;
    return r;
}
Val call(const Val& f, List& args) {  // used by apply
    if (auto p = std::get_if<Prim>(&f.v)) return run(*p, args);
    Guard g;
    fun = &LAMBDA;
    prim = nullptr;
    Frame fr = bind(f, args);
    Val r;
    for (size_t i = 2; i < lst(f).size(); i++) r = eval(lst(f)[i], &fr);
    return r;
}

Val eval(Val x, Frame* env) {
    static const std::string none;
    Guard g;
    Frame local;  // becomes the frame after a tail call
    for (;;) {    // each "continue" is a tail call: the loop replaces C++ recursion
        if (auto s = std::get_if<Sym>(&x.v)) {  // a local variable, else a global function
            auto it = env->find(s->n);
            if (it != env->end()) return it->second;
            it = G.find(s->n);
            if (it == G.end()) fail("unbound: " + s->n);
            return it->second;
        }
        if (!is<Ptr>(x) || !truthy(x)) return x;  // numbers, strings, primitives, nil
        Ptr keep = std::get<Ptr>(x.v);            // keeps this form alive while x moves on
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
        if (h == "setq") return (*env)[sym(arg(l, 1))] = eval(arg(l, 2), env);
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
            Val v = h == "and" ? T : Val{};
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

// ------------------------------------------------------------------ 6. repl
void repl(std::istream& in, const std::string& file) {  // file "" is the interactive prompt
    bool echo = file.empty();
    std::string buf, line;
    int nread = 0;
    auto where = [&](size_t done) {
        if (!echo) std::cout << file << ':' << nread - std::count(buf.begin() + done, buf.end(), '\n') + 1 << ": ";
    };
    while (echo && std::cout << (buf.empty() ? "> " : "  ") << std::flush, std::getline(in, line)) {
        buf += line + '\n';
        nread++;
        size_t i = 0, done = 0;
        try {
            for (;;) {
                skip(buf, i);
                done = i;
                prim = nullptr;
                fun = nullptr;
                Val v = eval(read(buf, i), &top);
                if (echo) {
                    print(v, std::cout);
                    std::cout << '\n';
                }
            }
        } catch (Eof&) {
            buf.erase(0, done);    // nothing left, or an incomplete form: keep reading
        } catch (std::exception& e) {         // in a file, say where the failing form starts
            where(done);
            std::cout << "error: " << e.what() << '\n';
            prim = nullptr;
            buf.clear();
        }
    }
    if (!buf.empty()) {
        where(0);
        std::cout << "error: unexpected end of input\n";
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
(defun print (x) (princ x) (princ "\n") x)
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
    (setq r (append r (list (f (nth i l)))))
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
    (if (f (nth j b) (nth i a))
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
    G["t"] = T;
    for (auto& p : prims) G[p.name] = Val{p};
    std::istringstream pre(prelude);
    repl(pre, "prelude");
    if (argc > 1) { std::ifstream f(argv[1]); repl(f, argv[1]); }
    else repl(std::cin, "");
}
