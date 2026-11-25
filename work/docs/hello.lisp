;;;; hello.lisp -- the smallest complete program.
;;;;
;;;; Run it:      sbcl --script hello.lisp

(defun greet (name)
  "Print a greeting to NAME."
  (format t "Hello, ~a!~%" name))

(greet "Lisp")
(format t "2 + 3 = ~a~%" (+ 2 3))
(format t "7 / 2 = ~a exactly, or ~a as a decimal~%" (/ 7 2) (/ 7 2.0))
