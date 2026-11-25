
;;;; wave.lisp -- numeric arrays and binary files: writes a chord to a WAV file.
;;;;
;;;; Run it:      sbcl --script wave.lisp
;;;; Then play chord.wav with any audio player.

(defparameter *sample-rate* 44100)

(defun sine (frequency seconds amplitude)
  "An array of samples of a sine wave. Samples are numbers between -1 and 1."
  (let* ((count (round (* seconds *sample-rate*)))
         (samples (make-array count :element-type 'double-float)))
    (dotimes (i count)                  ; DOTIMES counts i from 0 to count - 1
      (setf (aref samples i)            ; AREF reads or writes one array element
            (* amplitude (sin (/ (* 2 pi frequency i) *sample-rate*)))))
    samples))

(defun mix (a b)
  "A new array holding the sum of A and B, sample by sample."
  (map 'vector #'+ a b))

(defun fade (samples seconds)
  "Fade the start and the end of SAMPLES over SECONDS, to avoid clicks."
  (let ((ramp (round (* seconds *sample-rate*)))
        (last (- (length samples) 1)))
    (dotimes (i ramp)
      (let ((gain (/ i (float ramp))))
        (setf (aref samples i) (* gain (aref samples i)))
        (setf (aref samples (- last i)) (* gain (aref samples (- last i))))))
    samples))

;;; A WAV file stores numbers as bytes, lowest byte first.
(defun write-u16 (number stream)
  (write-byte (logand number 255) stream)
  (write-byte (logand (ash number -8) 255) stream))

(defun write-u32 (number stream)
  (write-u16 (logand number 65535) stream)
  (write-u16 (logand (ash number -16) 65535) stream))

(defun write-tag (text stream)
  (loop for character across text
        do (write-byte (char-code character) stream)))

(defun write-wav (path samples)
  "Write SAMPLES to PATH as a 16-bit mono WAV file."
  (with-open-file (out path :direction :output
                            :element-type '(unsigned-byte 8)
                            :if-exists :supersede)
    (let ((bytes (* 2 (length samples))))
      (write-tag "RIFF" out) (write-u32 (+ 36 bytes) out) (write-tag "WAVE" out)
      (write-tag "fmt " out) (write-u32 16 out)
      (write-u16 1 out)                        ; format: plain samples
      (write-u16 1 out)                        ; channels
      (write-u32 *sample-rate* out)
      (write-u32 (* 2 *sample-rate*) out)      ; bytes per second
      (write-u16 2 out)                        ; bytes per sample
      (write-u16 16 out)                       ; bits per sample
      (write-tag "data" out) (write-u32 bytes out)
      (loop for sample across samples
            do (write-u16 (logand (round (* 32767 (max -1 (min 1 sample)))) 65535)
                          out)))))

(defun main ()
  (let* ((seconds 2)
         (chord (mix (sine 261.63 seconds 0.3)       ; C4
                     (mix (sine 329.63 seconds 0.3)  ; E4
                          (sine 392.00 seconds 0.3)))))  ; G4
    (write-wav "chord.wav" (fade chord 0.02))
    (format t "Wrote chord.wav: ~d samples, ~d seconds~%" (length chord) seconds)))

(main)
