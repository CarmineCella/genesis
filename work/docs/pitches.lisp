;;;; pitches.lisp -- lists, functions and formatted output.
;;;; Pitches are MIDI note numbers: 60 is middle C, 69 is the A at 440 Hz.
;;;;
;;;; Run it:      sbcl --script pitches.lisp
;;;; Compile it:  sbcl --non-interactive --eval '(compile-file "pitches.lisp")'

;;; A global variable. The asterisks are a naming convention for globals.
(defparameter *note-names*
  '("C" "C#" "D" "D#" "E" "F" "F#" "G" "G#" "A" "A#" "B"))

(defun note-name (pitch)
  "The name of PITCH with its octave, as a string: 60 gives C4."
  (format nil "~a~d"
          (nth (mod pitch 12) *note-names*)
          (- (floor pitch 12) 1)))

(defun frequency (pitch)
  "The frequency of PITCH in hertz."
  (* 440.0 (expt 2 (/ (- pitch 69) 12.0))))

(defun transpose (pitches interval)
  "A new list with every pitch moved by INTERVAL semitones."
  ;; The lambda uses INTERVAL, a variable of the function around it.
  (mapcar (lambda (p) (+ p interval)) pitches))

(defun intervals (pitches)
  "The distance from each pitch to the next."
  ;; MAPCAR walks two lists side by side and stops at the shorter one.
  (mapcar #'- (rest pitches) pitches))

(defun scale (root steps)
  "The pitches reached from ROOT by taking each of STEPS in turn."
  (let ((result (list root)))          ; LET makes a local variable
    (dolist (step steps)               ; DOLIST visits each element
      (setf root (+ root step))
      (push root result))              ; PUSH adds at the front
    (reverse result)))

(defun show (title pitches)
  "Print a table of PITCHES under TITLE."
  (format t "~%~a~%" title)
  (dolist (p pitches)
    (format t "  ~3d  ~4a ~8,2f Hz~%" p (note-name p) (frequency p))))

(defun main ()
  (let ((major (scale 60 '(2 2 1 2 2 2 1))))
    (show "C major scale" major)
    (show "The same, a fifth higher" (transpose major 7))
    (format t "~%Steps of the scale: ~a~%" (intervals major))
    (format t "Highest to lowest:  ~a~%" (sort (copy-list major) #'>))))

(main)
