; tutorial.lisp -- a tour of the whole Genesis core.
; It uses the standard library, so load that first: genesis stdlib.lisp tutorial.lisp
; The comment after each line is what the line prints.

; ------------------------------------------------------------ 1. statements
; A program is a list of statements, one on each line. A statement is a name
; followed by its arguments: the name says what to do. A semicolon starts a
; comment that runs to the end of the line.

println "hello"                       ; => hello

; An argument that is itself a call is written between parentheses, with the
; name first. There are no operators between values: nesting does all the work.
println (+ 1 (* 2 3))                 ; => 7

; Between parentheses a call may run over several lines.
println (+ 1
           2
           3)                         ; => 6


; ---------------------------------------------------------------- 2. values
; There are five kinds of value: number, string, symbol, list, primitive.

println 42                            ; => 42
println "hello"                       ; => hello
println 'violin                       ; => violin
println '(1 "two" three)              ; => (1 "two" three)
println +                             ; => <+>
println (type 42)                     ; => number
println (type '(1 2))                 ; => list

; A quote stops evaluation: 'x is the symbol x, '(a b) is the list (a b).
; nil is the empty list.
println nil                           ; => nil
println (list)                        ; => nil


; ------------------------------------------------------ 3. numbers are arrays
; Every number is an array of doubles. A scalar is an array of length 1.
; Square brackets write an array of numbers.

println [1 2 3]                       ; => [1 2 3]
println (length 5)                    ; => 1
println (equal 5 [5])                 ; => 1

; Arithmetic works on whole arrays. A scalar combines with every element.
println (+ 1 2)                       ; => 3
println (* [1 2 3] 2)                 ; => [2 4 6]
println (+ [1 2 3] [10 20 30])        ; => [11 22 33]
println (- 5)                         ; => -5
println (/ 1 4)                       ; => 0.25
println (expt 2 10)                   ; => 1024
println (sqrt [4 9 16])               ; => [2 3 4]
println (floor 3.7)                   ; => 3
println (mod 7 3)                     ; => 1

; Making arrays: range counts, cat joins, build calls a function for each index.
println (range 5)                     ; => [0 1 2 3 4]
println (range 0 1 0.25)              ; => [0 0.25 0.5 0.75]
println (cat 1 2 [3 4])               ; => [1 2 3 4]
println (build 5 (fn (i) (* i i)))    ; => [0 1 4 9 16]

; Reducing arrays to one number.
println (sum [1 2 3 4])               ; => 10
println (maximum [3 9 2])             ; => 9
println (minimum [3 9 2])             ; => 2

; A whole computation without a loop: the mean of the squares of 0..99.
set x (range 100)
println (/ (sum (* x x)) (length x))  ; => 3283.5


; ------------------------------------------------------------------ 4. truth
; Comparisons give 1 for true and 0 for false, element by element.

println (< 1 2)                       ; => 1
println (< [1 5 3] 3)                 ; => [1 0 0]
println (= [1 2 3] [1 0 3])           ; => [1 0 1]

; False is: nil, an empty array, and any array that contains a zero.
; Everything else is true, including strings, symbols and non-empty lists.
println (if 0 "true" "false")         ; => false
println (if nil "true" "false")       ; => false
println (if [1 0 1] "true" "false")   ; => false
println (if [1 2 3] "true" "false")   ; => true
println (if "" "true" "false")        ; => true

; So (if (< a b) ...) on arrays is true only when it holds for every element.
; equal compares two whole values and gives a single 1 or 0.
println (equal [1 2 3] [1 2 3])       ; => 1
println (equal '(a (b)) '(a (b)))     ; => 1
println (not 0)                       ; => 1
println (null nil)                    ; => 1
println (null 0)                      ; => 0


; -------------------------------------------------------------- 5. variables
; set gives a name to a value. At the top level the name is shared by every
; file you load and by the REPL.

set rate 44100
set name "flute"
println (* 2 rate)                    ; => 88200

; Values never change. "Changing" a variable means giving the name a new value.
set v [1 2 3]
set w (cat v 4)
println v                             ; => [1 2 3]
println w                             ; => [1 2 3 4]


; -------------------------------------------------------------- 6. functions
; defun defines a global function: a name, the parameters and a body. The
; value of the body is the result.

defun square (x) (* x x)
println (square 7)                    ; => 49

; The body of a function is one form. A block, written in braces, holds
; several statements and gives the value of the last.
defun hypotenuse (a b) {
    set a2 (square a)               ; a2 and b2 are local to this call
    set b2 (square b)
    sqrt (+ a2 b2)
}
println (hypotenuse 3 4)              ; => 5

; Every line is a call, also a line with a single name: a variable alone on
; a line would be called as a function. To give back the value of a variable,
; use return.
defun mean-square (x) {
    set squares (* x x)
    set mean (/ (sum squares) (length squares))
    return mean
}
println (mean-square [1 2 3])         ; => 4.66666666666667

; A function sees ONLY its own arguments and the variables it sets itself.
; It does not see top-level variables: pass what it needs.
defun seconds (samples rate) (/ samples rate)
println (seconds 88200 rate)          ; => 2

; Functions are values. A name evaluates to its function, and you can pass it.
defun twice (f x) (f (f x))
println (twice square 3)              ; => 81
println (twice sqrt 16)               ; => 2

; fn makes a function without a name. It is just a list.
println ((fn (x) (+ x 1)) 41)         ; => 42
println (fn (x) (+ x 1))              ; => (fn (x) (+ x 1))
println square                        ; => (fn (x) (* x x))

; So set can keep a function in a variable of the current call: a helper that
; exists only inside quarter. Such a helper cannot call itself, because inside
; its own body the name half is not visible.
defun quarter (x) {
    set half (fn (v) (/ v 2))
    half (half x)
}
println (quarter 8)                   ; => 2

; defun is allowed only at the top level of a file, never inside another form.


; ------------------------------------------------------------ 7. control flow
println (if (< 1 2) 'smaller 'larger) ; => smaller
println (if (< 2 1) 'smaller)         ; => nil

; if takes one form for each branch. A block does several things in a branch.
if (> rate 40000) {
    set quality 'high
    set bits 24
} {
    set quality 'low
    set bits 16
}
println (list quality bits)           ; => (high 24)

; and stops at the first false value, or at the first true one.
println (and 1 2 3)                   ; => 3
println (and 1 0 3)                   ; => 0
println (or nil 0 7)                  ; => 7

; while repeats its body, one form, as long as the test is true.
set i 0
set total 0
while (< i 5) {
    set total (+ total i)
    set i (+ i 1)
}
println total                         ; => 10

; A function may call itself. When the call is the last thing it does,
; it uses no extra depth, so it can run as long as a loop.
defun count-down (n) (if (> n 0) (count-down (- n 1)) 'done)
println (count-down 100000)           ; => done

; Recursion that still has work to do after the call is limited to about a
; thousand levels; beyond that Genesis stops with "recursion too deep".
defun factorial (n) (if (< n 2) 1 (* n (factorial (- n 1))))
println (factorial 10)                ; => 3628800

; return leaves the function at once with a value, also from inside a loop.
defun index-of (x l) {
    set i 0
    while (< i (length l)) {
        if (equal (elt l i) x) (return i)
        set i (+ i 1)
    }
    return nil
}
println (index-of 'c '(a b c d))      ; => 2
println (index-of 'z '(a b c d))      ; => nil


; -------------------------------------------------------------- 8. sequences
; Lists, strings and arrays are all sequences. These functions work on all three.

println (length '(a b c))             ; => 3
println (length "hello")              ; => 5
println (elt '(a b c) 0)              ; => a
println (elt "hello" 1)               ; => e
println (elt [10 20 30] -1)           ; => 30
println (subseq '(a b c d) 1 3)       ; => (b c)
println (subseq "hello" 1)            ; => ello
println (subseq [0 1 2 3 4 5] 0 6 2)  ; => [0 2 4]
println (cat '(1 2) '(3) '(4 5))      ; => (1 2 3 4 5)
println (cat "ab" "cd")               ; => abcd

; Indices start at 0. A negative index counts from the end. An index outside
; the sequence is an error.

; subseq takes elements at a regular spacing; pick takes them at any positions,
; given as an array of indices. The result is a sequence of the same kind.
println (pick '(a b c d) [3 0 0])     ; => (d a a)
println (pick "hello" [4 0])          ; => oh
println (pick '(a b c d) (range 3 -1 -1))    ; => (d c b a)

; where gives the indices of the elements of an array that are not 0. With a
; comparison and pick it selects the elements for which a condition holds.
set d [5 -2 7 -9]
println (where (> d 0))               ; => [0 2]
println (pick d (where (> d 0)))      ; => [5 7]


; ------------------------------------------------------------------ 9. lists
; A list can hold anything, including other lists.

set note '(violin "A4" 440 [0.1 0.2])
println (first note)                  ; => violin
println (rest note)                   ; => ("A4" 440 [0.1 0.2])
println (prepend 'solo note)          ; => (solo violin "A4" 440 [0.1 0.2])
println (reverse '(1 2 3))            ; => (3 2 1)
println (list 1 (+ 1 1) 'three)       ; => (1 2 three)

; A list of pairs works as a small table.
set table '((violin 196) (viola 131) (cello 65))
println (assoc 'viola table)          ; => (viola 131)
println (elt (assoc 'cello table) 1)  ; => 65
println (assoc 'harp table)           ; => nil

println (sort '(5 3 9 1) <)           ; => (1 3 5 9)
println (sort table (fn (a b) (< (elt a 1) (elt b 1))))    ; => ((cello 65) (viola 131) (violin 196))

; Between lists and arrays.
println (list->array '(1 2 3))        ; => [1 2 3]
println (array->list [1 2 3])         ; => (1 2 3)


; ------------------------------------------ 10. functions applied to sequences
; map calls a function on each element and gives the list of results.

println (map square '(1 2 3))         ; => (1 4 9)
println (map + '(1 2 3) '(10 20 30))  ; => (11 22 33)

; A function cannot see the variables around it, so pass extra values as
; arguments: a sequence of length 1 is given to every call.
println (map * '(1 2 3) 5)            ; => (5 10 15)
defun scale-all (l k) (map (fn (x k) (* x k)) l k)
println (scale-all '(1 2 3) 10)       ; => (10 20 30)

; build does the same for the indices 0, 1, 2 ... and gives an array when
; every result is a number.
println (build 4 (fn (i step) (* i step)) 0.5)    ; => [0 0.5 1 1.5]

; apply calls a function with a list as its arguments.
println (apply + '(1 2 3))            ; => 6
println (apply maximum (list [3 9 2]))    ; => 9


; ---------------------------------------------------------------- 11. strings
; str joins the printed form of its arguments into one string.

println (str "take-" 3 ".wav")        ; => take-3.wav
println (str name " at " rate " Hz")  ; => flute at 44100 Hz
println (length (str 12345))          ; => 5

; princ prints its arguments one after the other, without a newline; println
; prints one value and a newline. Both give back what they printed last.
princ "a" "b" "c" "\n"                ; => abc


; ------------------------------------------------------------------ 12. files
; write-file saves values, one per line, exactly; read-file gives them back as a list.

write-file "tutorial.tmp" [0.1 0.2 0.3] '(violin "A4" 440) "some text"
set saved (read-file "tutorial.tmp")
println (length saved)                ; => 3
println (elt saved 0)                 ; => [0.1 0.2 0.3]
println (elt saved 1)                 ; => (violin "A4" 440)

; load reads a file of Genesis code and runs it:
;
;     load "my-library.lisp"
;
; Its functions become global, its top-level variables are shared with the
; file that loaded it, and its value is the value of the last statement. A
; return at the top level of a file ends the file. A file is looked for in the
; current folder, then in ~/.genesis


; ----------------------------------------------------------- 13. errors, help
; help shows how to call something. With no argument it lists everything.

help 'subseq                          ; => (subseq x start end? step?)
help scale-all                        ; => (scale-all l k)
help 'if                              ; => (if test then else?)

; In a signature, "x?" is optional and "..." means any number more.

; env gives two lists of names: the variables of the place where it is called,
; and all the global functions. At the top level the first list is your
; top-level variables; inside a function it is that call's arguments and locals.
defun inside (a b) {
    set c (+ a b)
    elt (env) 0
}
println (inside 1 2)                  ; => (a b c)
println (length (env))                ; => 2

; error stops the program with your message, unless a try catches it. Genesis
; adds the file, the line where the statement starts, and the function that
; was running:
;
;     defun check-pitch (p) (if (< p 0) (error "bad pitch: " p) p)
;     check-pitch -1
;
;     error: my-file.lisp:2: check-pitch > error: bad pitch: -1
;
; The same happens for mistakes Genesis finds itself:
;
;     + 1 "a"             +: expected a number, got "a"
;     elt '(1 2) 5        elt: index out of range: 5
;     floor 1 2           floor: expected (floor x)
;     nosuch 1            unbound: nosuch
;     42                  a statement starts with a name, got 42

; try runs a form. If the form fails, the error message goes in the variable
; you name, and the last form is run instead.
println (try (elt '(1 2) 5) msg (str "caught: " msg))    ; => caught: elt: index out of range: 5
println (try (+ 1 2) msg 'failed)     ; => 3

defun safe-elt (l i) (try (elt l i) msg nil)
println (safe-elt '(a b c) 1)         ; => b
println (safe-elt '(a b c) 7)         ; => nil

println "end of the tour"             ; => end of the tour

; eof

