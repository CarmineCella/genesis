; stdlib_test.lisp -- every function of the standard library against the value it should give.
; Run it with the library loaded first (genesis stdlib.lisp stdlib_test.lisp, or make test).

defun sort-leaves-its-argument () {
    set unsorted '(3 1 2)
    sort unsorted <
    return unsorted
}
set tests nil
set tests (cat tests (list
  (list "not"                     (list (not 0) (not nil) (not 5) (not "a")) '(1 1 0 0))
  (list "null"                    (list (null nil) (null 0) (null '(1)) (null [])) '(1 0 0 0))
  (list "numberp"                 (list (numberp 1) (numberp [1 2]) (numberp "1")) '(1 1 0))
  (list "stringp"                 (list (stringp "a") (stringp 'a)) '(1 0))
  (list "symbolp"                 (list (symbolp 'a) (symbolp "a")) '(1 0))
  (list "listp"                   (list (listp '(1)) (listp nil) (listp [1])) '(1 1 0))
  (list "mod"                     (list (mod 7 3) (mod -7 3) (mod 7 -3)) '(1 2 -2))
  (list "mod array"               (mod [5 6 7] 3)                 [2 0 1])
  (list "println value"           (println "")                    "")
  (list "prepend"                 (prepend 0 '(1 2))              '(0 1 2))
  (list "prepend to nil"          (prepend 'a nil)                '(a))
  (list "first"                   (list (first '(a b)) (first nil) (first [7 8])) '(a nil 7))
  (list "rest"                    (list (rest '(a b c)) (rest '(a)) (rest nil)) '((b c) nil nil))
  (list "reverse"                 (reverse '(1 2 3))              '(3 2 1))
  (list "reverse nil"             (reverse nil)                   nil)
  (list "assoc found"             (assoc 'b '((a 1) (b 2)))       '(b 2))
  (list "assoc string key"        (assoc "x" '(("x" 1)))          '("x" 1))
  (list "assoc missing"           (assoc 'z '((a 1)))             nil)
  (list "merge-sorted"            (merge-sorted '(1 4) '(2 3 5) <) '(1 2 3 4 5))
  (list "sort ascending"          (sort '(5 3 9 1 7) <)           '(1 3 5 7 9))
  (list "sort descending"         (sort '(5 3 9 1 7) >)           '(9 7 5 3 1))
  (list "sort with a fn"          (sort '((b 2) (a 1)) (fn (p q) (< (elt p 1) (elt q 1)))) '((a 1) (b 2)))
  (list "sort short"              (list (sort nil <) (sort '(1) <)) '(nil (1)))
  (list "sort keeps the order of equals" (sort '((b 1) (a 1) (c 0)) (fn (p q) (< (elt p 1) (elt q 1)))) '((c 0) (b 1) (a 1)))
  (list "sort does not change its argument" (sort-leaves-its-argument) '(3 1 2))
  (list "first, rest of a string" (list (first "ab") (rest "ab") (rest "a")) '("a" "b" nil))
  (list "reverse a list of lists" (reverse '((1 2) (3)))          '((3) (1 2)))
  (list "assoc takes the first match" (assoc 'a '((a 1) (a 2)))   '(a 1))
  (list "assoc skips what is not a list" (assoc 'b '(b 7 (b 2)))  '(b 2))
  (list "sort with a failing function" (try (sort '(2 1) (fn (a b) (nosuch a))) m m) "fn: unbound: nosuch")
  (list "first of a symbol fails" (try (first 'a) m m)            "first > length: expected a list, a string or an array, got a")
  (list "library functions are global" (listp (assoc 'sort (map list (elt (env) 1)))) 1)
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
