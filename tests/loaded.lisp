; loaded.lisp -- a file that core_test.lisp loads: a function, a variable, and a last value.

defun loaded-function (x) (* x 3)
set loaded-variable 7
quote last-value
