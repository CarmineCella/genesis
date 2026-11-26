; returns.lisp -- a file that core_test.lisp loads: a return at the top level ends the file.

set before-return 1
return 'ended-early
set after-return 1
