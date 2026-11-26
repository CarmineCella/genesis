; prelude.lisp -- the part of Genesis written in Genesis.
; Loaded by init from the current folder, or from ~/.genesis

(defun not (x) (if x 0 1))
(defun null (x) (equal x nil))
(defun numberp (x) (equal (type x) 'number))
(defun stringp (x) (equal (type x) 'string))
(defun symbolp (x) (equal (type x) 'symbol))
(defun listp (x) (equal (type x) 'list))
(defun mod (x y) (- x (* y (floor (/ x y)))))
(defun println (x) (princ x) (princ "\n") x)
(defun prepend (x l) (cat (list x) l))
(defun first (l) (if (< (length l) 1) nil (elt l 0)))
(defun rest (l) (if (< (length l) 2) nil (subseq l 1)))

(defun reverse (l)
  (set r nil) (set i 0)
  (while (< i (length l))
    (set r (prepend (elt l i) r))
    (set i (+ i 1)))
  r)

(defun assoc (key l)
  (set r nil) (set i 0)
  (while (and (not r) (< i (length l)))
    (if (and (listp (elt l i)) (equal (first (elt l i)) key)) (set r (elt l i)))
    (set i (+ i 1)))
  r)

(defun merge-sorted (a b f)   ; two sorted lists into one: the helper of sort
  (set r nil) (set i 0) (set j 0)
  (while (and (< i (length a)) (< j (length b)))
    (if (f (elt b j) (elt a i))
        (progn (set r (cat r (list (elt b j)))) (set j (+ j 1)))
        (progn (set r (cat r (list (elt a i)))) (set i (+ i 1)))))
  (cat r (subseq a i) (subseq b j)))

(defun sort (l f)
  (if (< (length l) 2)
      l
      (merge-sorted (sort (subseq l 0 (floor (/ (length l) 2))) f)
                    (sort (subseq l (floor (/ (length l) 2))) f)
                    f)))
