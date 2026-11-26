; stdlib.lisp -- the standard library: the part of Genesis written in Genesis.
; Not loaded automatically: name it before your own files (genesis stdlib.lisp file.lisp).
; It is found in the current folder, or in ~/.genesis
;
; A line is a statement: a name and its arguments. A body is one form; a block { ... } holds several statements.
; A comment that starts with three semicolons is the manual's text for the defun on its line;
; [Title] opens a group (see docs/reference.py).

defun not (x) (if x 0 1)                                   ;;; [Truth and kinds] 1 if `x` is false, else 0.
defun null (x) (equal x nil)                               ;;; 1 if `x` is `nil`, else 0.
defun numberp (x) (equal (type x) 'number)                 ;;; 1 if `x` is a number, else 0.
defun stringp (x) (equal (type x) 'string)                 ;;; 1 if `x` is a string, else 0.
defun symbolp (x) (equal (type x) 'symbol)                 ;;; 1 if `x` is a symbol, else 0.
defun listp (x) (equal (type x) 'list)                     ;;; 1 if `x` is a list, else 0.
defun mod (x y) (- x (* y (floor (/ x y))))                ;;; [Numbers and output] Remainder of `x` divided by `y`, with the sign of `y`; element by element.
defun println (x) {                                        ;;; Prints `x` and a new line; gives `x`.
    princ x "\n"
    return x
}
defun prepend (x l) (cat (list x) l)                       ;;; [Lists] The list `l` with `x` in front.
defun first (l) (if (< (length l) 1) nil (elt l 0))        ;;; The first element, or `nil` if there is none.
defun rest (l) (if (< (length l) 2) nil (subseq l 1))      ;;; Everything but the first element, or `nil` if nothing is left.

defun reverse (l) {                                        ;;; The list in reverse order.
    set r nil
    set i 0
    while (< i (length l)) {
        set r (prepend (elt l i) r)
        set i (+ i 1)
    }
    return r
}

defun assoc (key l) {                                      ;;; The first list in `l` whose first item equals `key`, or `nil`.
    set i 0
    while (< i (length l)) {
        if (and (listp (elt l i)) (equal (first (elt l i)) key)) (return (elt l i))
        set i (+ i 1)
    }
    return nil
}

defun merge-sorted (a b f) {                               ;;; Two sorted lists merged into one; used by `sort`.
    set r nil
    set i 0
    set j 0
    while (and (< i (length a)) (< j (length b))) {
        if (f (elt b j) (elt a i)) {
            set r (cat r (list (elt b j)))
            set j (+ j 1)
        } {
            set r (cat r (list (elt a i)))
            set i (+ i 1)
        }
    }
    cat r (subseq a i) (subseq b j)
}

defun sort (l f) {                                         ;;; The list sorted; `(f a b)` says whether `a` comes before `b`.
    if (< (length l) 2) (return l)
    set half (floor (/ (length l) 2))
    merge-sorted (sort (subseq l 0 half) f) (sort (subseq l half) f) f
}
