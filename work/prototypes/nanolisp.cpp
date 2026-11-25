// nanolisp.cpp -- experiment: the smallest usable core of microlisp.cpp.
//
// Five special forms (quote if while setq defun), 17 primitives, four value
// types (number, string, symbol, immutable list). No lambda, no tail calls,
// no and/or, no descriptive type errors. Everything else is Lisp (prelude).
//
// Build:  c++ -std=c++17 -O2 -o nanolisp nanolisp.cpp
// Run:    ./nanolisp            (REPL)
//         ./nanolisp file.lisp  (run a file)

#include <cmath>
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

struct Val;
using List = std::vector<Val>;
using Ptr = std::shared_ptr<const List>;
struct Sym { std::string n; bool operator==(const Sym& o) const { return n == o.n; } };
struct Val { std::variant<Ptr, double, std::string, Sym> v; };  // null Ptr = nil = empty list = false
using Frame = std::map<std::string, Val>;                       // one function call's variables
struct Eof {};                                                  // the reader ran out of input

std::map<std::string, Val> defs;  // user functions: name -> ((params) body...)
Frame top;                        // variables of the top level
const Val T{Sym{"t"}};

[[noreturn]] void fail(const std::string& m) { throw std::runtime_error(m); }
Val mk(List l) { return l.empty() ? Val{} : Val{std::make_shared<const List>(std::move(l))}; }
bool truthy(const Val& x) { auto p = std::get_if<Ptr>(&x.v); return !p || *p; }
bool isStr(const Val& x) { return std::holds_alternative<std::string>(x.v); }
double num(const Val& x) { return std::get<double>(x.v); }  // std::get throws on a wrong type
const std::string& str(const Val& x) { return std::get<std::string>(x.v); }
const std::string& sym(const Val& x) { return std::get<Sym>(x.v).n; }
const List& lst(const Val& x) { static const List e; auto& p = std::get<Ptr>(x.v); return p ? *p : e; }

void pr(const Val& x) {
    if (auto p = std::get_if<Ptr>(&x.v)) {
        if (!*p) { std::cout << "nil"; return; }
        std::cout << '(';
        for (size_t i = 0; i < (*p)->size(); i++) { if (i) std::cout << ' '; pr((**p)[i]); }
        std::cout << ')';
    } else if (auto d = std::get_if<double>(&x.v)) std::cout << *d;
    else std::cout << (isStr(x) ? str(x) : sym(x));
}

void skip(const std::string& s, size_t& i) {  // blanks and ; comments
    for (;;) {
        while (i < s.size() && isspace((unsigned char)s[i])) i++;
        if (i < s.size() && s[i] == ';') while (i < s.size() && s[i] != '\n') i++;
        else return;
    }
}
Val read(const std::string& s, size_t& i) {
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

Val eval(const Val& x, Frame& env);
Val call(const std::string& name, List& args);
void repl(std::istream& in, bool echo);

#define P(name, ...) {name, [](List& a) -> Val { __VA_ARGS__ }}
#define NUM(name, op) P(name, return Val{num(a.at(0)) op num(a.at(1))};)
std::map<std::string, Val (*)(List&)> prims = {
    NUM("+", +), NUM("-", -), NUM("*", *), NUM("/", /),
    P("floor", return Val{std::floor(num(a.at(0)))};),
    P("<", return num(a.at(0)) < num(a.at(1)) ? T : Val{};),
    P("eq", return a.at(0).v == a.at(1).v ? T : Val{};),  // atoms by value, lists by identity
    P("type-of", static const char* n[] = {"list", "number", "string", "symbol"};
                 return Val{Sym{n[a.at(0).v.index()]}};),
    P("list", return mk(a);),
    P("progn", return a.empty() ? Val{} : a.back();),  // arguments are evaluated in order anyway
    P("length", return Val{double(isStr(a.at(0)) ? str(a[0]).size() : lst(a[0]).size())};),
    P("nth", double n = num(a.at(0)); const List& l = lst(a.at(1));
             return n >= 0 && n < l.size() ? l[size_t(n)] : Val{};),
    P("append", if (isStr(a.at(0))) return Val{str(a[0]) + str(a.at(1))};  // two lists or two strings
                List r = lst(a[0]); r.insert(r.end(), lst(a.at(1)).begin(), lst(a.at(1)).end()); return mk(r);),
    P("subseq", bool s = isStr(a.at(0)); double n = s ? str(a[0]).size() : lst(a[0]).size();
                double b = num(a.at(1)), e = a.size() > 2 ? num(a[2]) : n;
                if (b < 0 || b > e || e > n) fail("subseq: out of range");
                if (s) return Val{str(a[0]).substr(size_t(b), size_t(e - b))};
                return mk(List(lst(a[0]).begin() + size_t(b), lst(a[0]).begin() + size_t(e)));),
    P("apply", List r = lst(a.at(1)); return call(sym(a.at(0)), r);),
    P("princ", pr(a.at(0)); return a[0];),
    P("load", std::ifstream f(str(a.at(0))); if (!f) fail("cannot open file"); repl(f, false); return T;),
};

Val eval(const Val& x, Frame& env) {
    if (auto s = std::get_if<Sym>(&x.v)) {
        if (s->n == "t") return x;
        auto it = env.find(s->n);
        if (it == env.end()) fail("unbound variable: " + s->n);
        return it->second;
    }
    if (!truthy(x) || !std::holds_alternative<Ptr>(x.v)) return x;  // nil, numbers, strings
    const List& l = lst(x);
    std::string h = std::holds_alternative<Sym>(l[0].v) ? sym(l[0]) : "";
    if (h == "quote") return l.at(1);
    if (h == "if") return truthy(eval(l.at(1), env)) ? eval(l.at(2), env) : l.size() > 3 ? eval(l[3], env) : Val{};
    if (h == "setq") return env[sym(l.at(1))] = eval(l.at(2), env);
    if (h == "defun") { defs[sym(l.at(1))] = mk(List(l.begin() + 2, l.end())); return l[1]; }
    if (h == "while") {
        while (truthy(eval(l.at(1), env))) for (size_t i = 2; i < l.size(); i++) eval(l[i], env);
        return Val{};
    }
    List args;
    for (size_t i = 1; i < l.size(); i++) args.push_back(eval(l[i], env));
    return call(h, args);
}

Val call(const std::string& name, List& args) {
    auto d = defs.find(name);
    if (d == defs.end()) {
        auto p = prims.find(name);
        if (p == prims.end()) fail("undefined function: " + name);
        return p->second(args);
    }
    Val f = d->second, r;  // the copy keeps the body alive if the function redefines itself
    const List &fl = lst(f), &ps = lst(fl.at(0));
    if (ps.size() != args.size()) fail(name + ": wrong number of arguments");
    Frame fr;
    for (size_t i = 0; i < ps.size(); i++) fr[sym(ps[i])] = args[i];
    for (size_t i = 1; i < fl.size(); i++) r = eval(fl[i], fr);
    return r;
}

void repl(std::istream& in, bool echo) {  // the same loop reads the prompt, a file, the prelude
    std::string buf, line;
    while (echo && std::cout << (buf.empty() ? "> " : "  ") << std::flush, std::getline(in, line)) {
        buf += line + '\n';
        size_t i = 0, done = 0;
        try {
            for (;;) {
                skip(buf, i); done = i;
                Val v = eval(read(buf, i), top);
                if (echo) { pr(v); std::cout << '\n'; }
            }
        }
        catch (Eof&) { buf.erase(0, done); }  // nothing left, or an incomplete form: keep reading
        catch (std::exception& e) { std::cout << "error: " << e.what() << '\n'; buf.clear(); }
    }
}

const char* prelude = R"lisp(
(defun not (x) (if x nil t))
(defun null (x) (if x nil t))
(defun and (a b) (if a b nil))   ; two arguments, both always evaluated
(defun or (a b) (if a a b))
(defun = (a b) (eq a b))
(defun /= (a b) (not (eq a b)))
(defun > (a b) (< b a))
(defun <= (a b) (not (< b a)))
(defun >= (a b) (not (< a b)))
(defun abs (x) (if (< x 0) (- 0 x) x))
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
(defun funcall (f x) (apply f (list x)))

(defun equal (a b)
  (if (and (and (listp a) a) (and (listp b) b))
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
    (if (listp (nth i l))
        (if (equal (first (nth i l)) key) (setq r (nth i l))))
    (setq i (+ i 1)))
  r)

(defun merge (a b f)
  (setq r nil) (setq i 0) (setq j 0)
  (while (and (< i (length a)) (< j (length b)))
    (if (apply f (list (nth j b) (nth i a)))
        (progn (setq r (append r (list (nth j b)))) (setq j (+ j 1)))
        (progn (setq r (append r (list (nth i a)))) (setq i (+ i 1)))))
  (append r (append (subseq a i) (subseq b j))))

(defun sort (l f)
  (if (< (length l) 2)
      l
      (merge (sort (subseq l 0 (floor (/ (length l) 2))) f)
             (sort (subseq l (floor (/ (length l) 2))) f)
             f)))
)lisp";

int main(int argc, char** argv) {
    std::cout.precision(10);
    std::istringstream pre(prelude);
    repl(pre, false);
    if (argc > 1) { std::ifstream f(argv[1]); repl(f, false); }
    else repl(std::cin, true);
}
