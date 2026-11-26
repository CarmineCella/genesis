; core_test.lisp -- every special form and primitive against the value it should give.
; It uses nothing from the standard library: run it alone (genesis core_test.lisp, or make test).
; Errors are tested through try, which gives their message. It loads loaded.lisp and returns.lisp.

defun near (a b) (< (maximum (abs (- a b))) 1e-9)   ; equal within rounding, for results that are not exact
defun with-block (x) {
    set y (* x 2)
    + y 1
}
defun no-arguments () 42
defun line-is-a-call () {
    set a (no-arguments)
    no-arguments                                      ; a name alone on a line is a call with no arguments
}
set tests nil

; ------------------------------------------------------------ special forms
set tests (cat tests (list
  (list "quote symbol"            (quote a)                       'a)
  (list "quote list"              '(1 (2 b) "c")                  (list 1 (list 2 'b) "c"))
  (list "fn is a list"            (fn (x) (* x x))                '(fn (x) (* x x)))
  (list "fn called"               ((fn (x y) (- x y)) 10 3)       7)
  (list "fn with a nil body"      ((fn () nil))                   nil)
  (list "fn with a block"         ((fn (x) { + x 1 }) 6)          7)
  (list "function with a block"   (with-block 3)                  7)
  (list "a line is a call"        (line-is-a-call)                42)
  (list "if true"                 (if 1 'yes 'no)                 'yes)
  (list "if false"                (if 0 'yes 'no)                 'no)
  (list "if no else"              (if nil 'yes)                   nil)
  (list "if nil is false"         (if nil 1 2)                    2)
  (list "if empty array is false" (if [] 1 2)                     2)
  (list "if array with a zero"    (if [1 0 1] 1 2)                2)
  (list "if array without zero"   (if [1 -2 3] 1 2)               1)
  (list "if string is true"       (if "" 1 2)                     1)
  (list "if symbol is true"       (if 'a 1 2)                     1)
  (list "if list is true"         (if '(0) 1 2)                   1)
  (list "progn"                   (progn 1 2 3)                   3)
  (list "progn empty"             (progn)                         nil)
  (list "block"                   { + 1 2 }                       3)
  (list "block empty"             {}                              nil)
  (list "block is a progn"        '{ f (b) "c" }                  '(progn (f (b) "c")))
  (list "block in a branch"       (if 0 'no { + 5 1 })            6)
  (list "and all true"            (and 1 2 3)                     3)
  (list "and stops at false"      (and 1 0 (error "not reached")) 0)
  (list "and empty"               (and)                           1)
  (list "or first true"           (or nil 0 7 (error "not reached")) 7)
  (list "or all false"            (or 0 nil)                      nil)
  (list "or empty"                (or)                            0)
))

set i 0
set acc 0
while (< i 5) {
    set acc (+ acc i)
    set i (+ i 1)
}
defun twice (x) (* x 2)
defun count-up (i n) (if (< i n) (count-up (+ i 1) n) i)        ; a tail call: runs in constant depth
defun count-and (i n) (and (< i n) (count-and (+ i 1) n))
defun apply-twice (f x) (f (f x))
defun locals (x) {
    set y (* x 10)
    set x (+ x 1)
    list x y
}
set tests (cat tests (list
  (list "while"                   acc                             10)
  (list "while value"             (while 0 nil)                   nil)
  (list "set value"               (set z 42)                      42)
  (list "set variable"            z                               42)
  (list "defun value"             (twice 21)                      42)
  (list "defun is a fn list"      twice                           '(fn (x) (* x 2)))
  (list "defun with a block"      (locals 1)                      '(2 10))
  (list "function as argument"    (apply-twice twice 5)           20)
  (list "primitive as argument"   (apply-twice sqrt 16)           2)
  (list "tail call, 100000 deep"  (count-up 0 100000)             100000)
  (list "tail call through and"   (count-and 0 100000)            0)
))

; ------------------------------------------------------- arithmetic, arrays
set tests (cat tests (list
  (list "+"                       (+ 1 2)                         3)
  (list "+ several"               (+ 1 2 3 4)                     10)
  (list "+ one argument"          (+ 5)                           5)
  (list "+ array and scalar"      (+ [1 2 3] 10)                  [11 12 13])
  (list "+ two arrays"            (+ [1 2 3] [10 20 30])          [11 22 33])
  (list "-"                       (- 10 3 2)                      5)
  (list "- negate"                (- 5)                           -5)
  (list "- negate array"          (- [1 -2])                      [-1 2])
  (list "*"                       (* 2 3 4)                       24)
  (list "* scalar and array"      (* 2 [1 2 3])                   [2 4 6])
  (list "/"                       (/ 20 2 5)                      2)
  (list "/ reciprocal"            (/ 4)                           0.25)
  (list "/ by zero"               (/ 1 0)                         (- (/ -1 0)))
  (list "expt"                    (expt 2 10)                     1024)
  (list "expt array"              (expt [1 2 3] 2)                [1 4 9])
  (list "<"                       (< 1 2)                         1)
  (list "< false"                 (< 2 1)                         0)
  (list "< elementwise"           (< [1 5 3] 3)                   [1 0 0])
  (list "<="                      (<= [1 3 5] 3)                  [1 1 0])
  (list "="                       (= [1 2 3] [1 0 3])             [1 0 1])
  (list ">"                       (> [1 5 3] 3)                   [0 1 0])
  (list ">="                      (>= [1 3 5] 3)                  [0 1 1])
  (list "/="                      (/= [1 2 3] 2)                  [1 0 1])
  (list "abs"                     (abs [-1 2 -3])                 [1 2 3])
  (list "sqrt"                    (sqrt [4 9 16])                 [2 3 4])
  (list "exp"                     (near (exp 1) 2.718281828459045) 1)
  (list "log"                     (near (log (exp 2)) 2)          1)
  (list "floor"                   (floor [1.7 -1.2 3])            [1 -2 3])
  (list "sin"                     (near (sin [0 1]) [0 0.8414709848078965]) 1)
  (list "cos"                     (near (cos [0 1]) [1 0.5403023058681398]) 1)
  (list "tan"                     (near (tan 1) 1.5574077246549023) 1)
  (list "atan"                    (near (* 4 (atan 1)) 3.141592653589793) 1)
  (list "range end"               (range 5)                       [0 1 2 3 4])
  (list "range start end"         (range 2 5)                     [2 3 4])
  (list "range step"              (range 0 1 0.25)                [0 0.25 0.5 0.75])
  (list "range down"              (range 5 0 -2)                  [5 3 1])
  (list "range empty"             (range 5 0)                     [])
  (list "sum"                     (sum (range 101))               5050)
  (list "sum empty"               (sum [])                        0)
  (list "maximum"                 (maximum [3 9 2])               9)
  (list "minimum"                 (minimum [3 9 2])               2)
  (list "array->list"             (array->list [1 2 3])           '(1 2 3))
  (list "list->array"             (list->array '(1 2 3))          [1 2 3])
  (list "array literal"           [1 2.5 -3 1e3]                  (cat 1 2.5 -3 1000))
  (list "scalar is array of one"  (equal 5 [5])                   1)
))

; ---------------------------------------------- sequences: list, string, array
set tests (cat tests (list
  (list "length list"             (length '(a b c))               3)
  (list "length nil"              (length nil)                    0)
  (list "length string"           (length "hello")                5)
  (list "length array"            (length (range 10))             10)
  (list "length scalar"           (length 7)                      1)
  (list "elt list"                (elt '(a b c) 1)                'b)
  (list "elt from the end"        (elt '(a b c) -1)               'c)
  (list "elt string"              (elt "hello" 1)                 "e")
  (list "elt array"               (elt [10 20 30] 2)              30)
  (list "pick array"              (pick [10 20 30 40] [3 0 0])    [40 10 10])
  (list "pick list"               (pick '(a b c) [2 -1 0])        '(c c a))
  (list "pick string"             (pick "hello" [4 0])            "oh")
  (list "pick one from a list"    (pick '(a b c) 1)               '(b))
  (list "pick none"               (list (pick '(a b) []) (pick "ab" []) (pick [1 2] [])) (list nil "" []))
  (list "pick reverses"           (pick '(a b c) (range 2 -1 -1)) '(c b a))
  (list "where"                   (where [0 3 0 -1])              [1 3])
  (list "where none"              (where [0 0])                   [])
  (list "where filters"           (pick [5 -2 7 -9] (where (> [5 -2 7 -9] 0))) [5 7])
  (list "subseq list"             (subseq '(a b c d) 1 3)         '(b c))
  (list "subseq to the end"       (subseq '(a b c d) 2)           '(c d))
  (list "subseq negative end"     (subseq '(a b c d) 0 -1)        '(a b c))
  (list "subseq step"             (subseq [0 1 2 3 4 5] 0 6 2)    [0 2 4])
  (list "subseq string"           (subseq "hello" 1 4)            "ell")
  (list "subseq empty"            (subseq '(a b) 1 1)             nil)
  (list "cat lists"               (cat '(1) '(2 3) nil '(4))      '(1 2 3 4))
  (list "cat strings"             (cat "ab" "cd" "e")             "abcde")
  (list "cat arrays"              (cat [1] [2 3] [] 4)            [1 2 3 4])
  (list "cat one"                 (cat '(1 2))                    '(1 2))
  (list "list"                    (list 1 "a" 'b [1 2] nil)       '(1 "a" b [1 2] nil))
  (list "list empty"              (list)                          nil)
  (list "equal numbers"           (equal 1 1)                     1)
  (list "equal arrays"            (equal [1 2] [1 2])             1)
  (list "equal arrays differ"     (equal [1 2] [1 3])             0)
  (list "equal sizes differ"      (equal [1 2] [1 2 3])           0)
  (list "equal nested lists"      (equal '(1 (2 "x" [3])) (list 1 (list 2 "x" [3]))) 1)
  (list "equal types differ"      (equal "1" 1)                   0)
  (list "equal symbols"           (equal 'a 'a)                   1)
  (list "equal primitives"        (list (equal + +) (equal + -))  '(1 0))
  (list "type number"             (type 1)                        'number)
  (list "type list"               (type '(1))                     'list)
  (list "type nil"                (type nil)                      'list)
  (list "type string"             (type "a")                      'string)
  (list "type symbol"             (type 'a)                       'symbol)
  (list "type primitive"          (type +)                        'primitive)
  (list "type function"           (type twice)                    'list)
))

; ----------------------------------------------------------- functions on functions
defun add3 (a b c) (+ a b c)
set tests (cat tests (list
  (list "map"                     (map twice '(1 2 3))            '(2 4 6))
  (list "map with fn"             (map (fn (x) (* x x)) '(1 2 3)) '(1 4 9))
  (list "map primitive"           (map sqrt '(4 9))               '(2 3))
  (list "map two lists"           (map + '(1 2 3) '(10 20 30))    '(11 22 33))
  (list "map shortest"            (map + '(1 2 3) '(10 20))       '(11 22))
  (list "map with a constant"     (map * '(1 2 3) 5)              '(5 10 15))
  (list "map constant in a list"  (map list '(1 2) (list 'k))     '((1 k) (2 k)))
  (list "map over an array"       (map twice [1 2 3])             '(2 4 6))
  (list "map over a string"       (map (fn (c) (cat c c)) "ab")   '("aa" "bb"))
  (list "map nil"                 (map twice nil)                 nil)
  (list "build array"             (build 4 (fn (i) (* i i)))      [0 1 4 9])
  (list "build list"              (build 2 (fn (i) (list i)))     '((0) (1)))
  (list "build with a constant"   (build 3 (fn (i k) (* i k)) 10) [0 10 20])
  (list "build zero"              (build 0 twice)                 [])
  (list "apply"                   (apply + '(1 2 3))              6)
  (list "apply leading arguments" (apply add3 1 '(2 3))           6)
  (list "apply a fn"              (apply (fn (a b) (- a b)) '(10 3)) 7)
  (list "apply as a value"        (map apply (list + *) (list '(2 3))) '(5 6))
))

; ------------------------------------------------------------------ text, files
write-file "genesis-test.tmp" (range 0 1 0.1) '(violin "A4" 440 [0.1 0.2]) "a \"quoted\"\nline" (/ 1 3)
set data (read-file "genesis-test.tmp")
set tests (cat tests (list
  (list "str"                     (str "take " 3 ".wav")          "take 3.wav")
  (list "str values"              (str 'a [1 2] '(b "c") 0.5)     "a[1 2](b \"c\")0.5")
  (list "str empty"               (str)                           "")
  (list "princ value"             (princ "")                      "")
  (list "princ several"           (princ "" "")                   "")
  (list "write-file value"        (write-file "genesis-test.tmp2") "genesis-test.tmp2")
  (list "read-file count"         (length data)                   4)
  (list "read-file array, exact"  (elt data 0)                    (range 0 1 0.1))
  (list "read-file list"          (elt data 1)                    '(violin "A4" 440 [0.1 0.2]))
  (list "read-file string"        (elt data 2)                    "a \"quoted\"\nline")
  (list "read-file number, exact" (elt data 3)                    (/ 1 3))
  (list "read-file not evaluated" (read-file "genesis-test.tmp2") nil)
))

set loaded (load "loaded.lisp")
set tests (cat tests (list
  (list "load value"              loaded                          'last-value)
  (list "load defines functions"  (loaded-function 4)             12)
  (list "load sets variables"     loaded-variable                 7)
  (list "help value"              (help 'map)                     nil)
))

defun names-inside (a b) {                                       ; the variables of one call
    set c 1
    elt (env) 0
}
defun has (name l) (> (sum (list->array (map equal l (list name)))) 0)
set tests (cat tests (list
  (list "env shape"               (length (env))                  2)
  (list "env top-level variable"  (has 'loaded-variable (elt (env) 0)) 1)
  (list "env has no functions among the variables" (has 'map (elt (env) 0)) 0)
  (list "env primitive"           (has 'map (elt (env) 1))        1)
  (list "env defined function"    (has 'twice (elt (env) 1))      1)
  (list "env inside a function"   (names-inside 1 2)              '(a b c))
))

; ------------------------------------------------------------------- try, errors
defun caught (l i) (try (elt l i) msg (list 'caught msg))
defun deep (n) (+ 1 (deep n))
defun handler-sees-variables (x) {
    set y 10
    try (error "no") msg (+ x y)
}
defun try-sets-variable () {
    try (error "bad " 7) why nil
    return why
}
set tests (cat tests (list
  (list "try without an error"    (try (+ 1 2) msg 'failed)       3)
  (list "try gives the message"   (try (+ 1 "a") msg msg)         "+: expected a number, got \"a\"")
  (list "try sets the variable"   (try-sets-variable)             "try-sets-variable > error: bad 7")
  (list "try names the function"  (caught '(1) 5)                 '(caught "caught > elt: index out of range: 5"))
  (list "try handler sees the variables" (handler-sees-variables 1) 11)
  (list "try, then another error" (list (try (+ 1 "a") m 0) (try nosuch m m)) '(0 "unbound: nosuch"))
  (list "try inside try"          (try (try (error "in") m (error "out, " m)) m m) "error: out, error: in")
  (list "try recursion too deep"  (try (deep 1) m m)              "deep: recursion too deep")
  (list "tail calls after a try"  (count-up 0 100000)             100000)
  (list "error: unbound"          (try nosuch m m)                "unbound: nosuch")
  (list "error: sizes"            (try (+ [1 2 3] [1 2]) m m)     "+: incompatible sizes")
  (list "error: index"            (try (elt '(a b) 2) m m)        "elt: index out of range: 2")
  (list "error: index not whole"  (try (elt '(a b) 0.5) m m)      "elt: index out of range: 0.5")
  (list "error: index not single" (try (elt '(a b) [0 1]) m m)    "elt: expected a scalar, got [0 1]")
  (list "error: pick"             (try (pick '(a b) [0 2]) m m)   "pick: index out of range: 2")
  (list "error: primitive arity"  (try (floor 1 2) m m)           "floor: expected (floor x)")
  (list "error: form arity"       (try (if) m m)                  "expected (if test then else?)")
  (list "error: while body is one form" (try (while 1 2 3) m m)   "expected (while test body)")
  (list "error: fn needs a body"  (try (fn (x)) m m)              "expected (fn params body)")
  (list "error: arguments"        (try (twice 1 2) m m)           "twice: wrong number of arguments, expected (x)")
  (list "error: not a function"   (try (5 1) m m)                 "fn: not a function: 5")
  (list "error: empty array"      (try (maximum []) m m)          "maximum: empty array")
  (list "error: range"            (try (range 0 1 0) m m)         "range: invalid range")
  (list "error: cat kinds"        (try (cat '(1) "a") m m)        "cat: expected a list, got \"a\"")
  (list "error: missing file"     (try (read-file "no-such-file.tmp") m m) "read-file: cannot open no-such-file.tmp")
))

; ------------------------------------------------------------------- return
defun sign (x) {
    if (< x 0) (return 'negative)
    return 'positive
}
defun find-index (x l) {
    set i 0
    while (< i (length l)) {
        if (equal (elt l i) x) (return i)
        set i (+ i 1)
    }
    return nil
}
defun return-in-try () (try (return 5) msg 'caught)
defun return-in-argument () (+ 1 (return 7))
defun inner-returns () (return 1)
defun outer-goes-on () {
    inner-returns
    return 'went-on
}
defun count-return (i n) (if (< i n) (count-return (+ i 1) n) (return i))
set returned (load "returns.lisp")
set tests (cat tests (list
  (list "return at the end"       ((fn (x) (return (* x 2))) 4)   8)
  (list "return early"            (list (sign -1) (sign 1))       '(negative positive))
  (list "return from a loop"      (list (find-index 3 [5 3 9]) (find-index 7 [5 3 9])) '(1 nil))
  (list "return is not caught by try" (return-in-try)             5)
  (list "return from an argument" (return-in-argument)            7)
  (list "return leaves one function only" (outer-goes-on)         'went-on)
  (list "return in a mapped fn"   (map (fn (x) (if (< x 0) (return 0) x)) [-1 2 -3]) '(0 2 0))
  (list "return as a tail call"   (count-return 0 100000)         100000)
  (list "return ends a loaded file" (list returned before-return (try after-return msg 'not-set)) '(ended-early 1 not-set))
  (list "error: return needs a value" (try (return) m m)          "expected (return value)")
))

; ------------------------------------------------------------------- runner
set failed 0
set i 0
while (< i (length tests)) {
    set one (elt tests i)
    if (equal (elt one 1) (elt one 2)) nil {
        set failed (+ failed 1)
        princ (str "FAIL  " (elt one 0) ":  got " (list (elt one 1)) "  expected " (list (elt one 2)) "\n")
    }
    set i (+ i 1)
}
princ (str (length tests) " tests, " failed " failed\n")
if (> failed 0) (error failed " test(s) failed")
