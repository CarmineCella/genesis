# Genesis

Genesis is a small programming language in the Lisp family, built around arrays of numbers. The interpreter is one C++17 header, `src/core.h`, with no dependencies beyond the standard library; two more headers add a system library and a signal library.

It is meant for numeric work, such as sound and signal processing, where most of the computing happens on whole arrays, and for people who want an interpreter small enough to read in one sitting and embed in their own program.

## Three ideas

- **Every number is an array.** A single number is an array of length 1, and arithmetic works on whole arrays at once. Loops over elements are rarely needed.
- **Functions are global and self-contained.** A function sees only its own arguments and the variables it sets itself. There are no closures and no global variables: whatever a function needs is passed to it.
- **Values never change.** Lists, arrays and strings are built once; a "modification" always makes a new value.

These choices keep the interpreter small and safe. With no closures and no mutation, plain reference counting frees everything. Deep recursion, deeply nested data and malformed input are meant to end in an error message, not a crash.

## Where it comes from

Genesis is a hybrid: a Lisp, but not a dialect of Scheme or of Common Lisp.

- **From Scheme, the mechanics.** One namespace, a call whose first position is evaluated like any other expression (no `funcall`, no `#'`), and tail calls that use no stack.
- **From Lisp in general, the foundations.** A program is made of lists, a quote keeps a list from being evaluated, and `nil` is the empty list.
- **From Python and NumPy, most names.** `def`, `print`, `range`, `map`, `sum`, `max`, `slice`, `where`, `sort`.
- **From APL and its descendants, the data.** Every number is an array, and arithmetic works element by element.
- **From C, the layout.** Named functions are all global, and a body of several statements is a block in braces.
- **From Tcl and the shell, the statement.** A line is a name and its arguments, with no parentheses around it.

It is a Lisp because a program is made of the same lists as its data, but a dialect of neither: it has no closures, no pairs (`cons`, `car`, `cdr`) and no mutation, and 0 is false.

## A taste

A program is a list of statements, one per line. A statement is a name followed by its arguments; a call used as an argument goes between parentheses. Lines starting with `>` are typed at the interactive prompt; the line after is the answer.

```
> * [1 2 3] 10
[10 20 30]

> def mtof (m) (* 440 (pow 2 (/ (- m 69) 12)))     # MIDI note to frequency
mtof
> mtof [60 64 67]                                     # works on a whole chord
[261.625565300599 329.62755691287 391.995435981749]

> set d [5 -2 7 -9]
[5 -2 7 -9]
> pick d (where (> d 0))                              # the positive elements, no loop
[5 7]

> def rms (x) (sqrt (/ (sum (* x x)) (length x)))
rms
> rms (sin (/ (range 44100) 100))
0.706815841927599
```

Several statements go in a block, between braces:

```
def index-of (x l) {
    set i 0
    while (< i (length l)) {
        if (equal (at l i) x) (return i)
        set i (+ i 1)
    }
    return nil
}
```

```
> index-of 'cello '(violin viola cello)
2
```

A function cannot see variables outside itself, so its argument list tells you everything it depends on:

```
> set rate 44100
44100
> def seconds (samples) (/ samples rate)
seconds
> seconds 88200
error: seconds: unbound: rate

> def seconds (samples rate) (/ samples rate)
seconds
> seconds 88200 rate
2
```

## Building and running

You need a C++17 compiler and `make`.

```sh
make                 # builds the program genesis
make test            # runs the tests
sudo make install    # optional: copies genesis to /usr/local/bin, and the .gen libraries and the manual to ~/.genesis
```

```sh
./genesis                              # starts the interactive prompt (Ctrl-D to leave)
./genesis a.gen b.gen                # runs the files in order, then stops
./genesis src/stdlib.gen a.gen       # the same, with the standard library loaded first
./genesis -i src/stdlib.gen           # runs the files, then starts the prompt
./genesis a.gen -- take1.wav 0.5      # the words after -- are not run: a.gen reads them with (args)
./genesis -x a.gen                    # lets a.gen start other programs with run
```

The status of the program is 0, 1 after an error, or the code given to `exit`.

The standard library (`not`, `first`, `rest`, `sort`, `assoc`, `println` and others) is written in Genesis and is not loaded automatically: name it before your own files, or type `load "stdlib.gen"` at the prompt. A file is looked for as it is named, then beside the file that loads it, then in `~/.genesis`.

At the prompt, `help` lists every form and function, and `help 'name` shows how to call one. A line is always a call, so to see the value of a variable type `return x`.

## The libraries

Besides the core, the program has two libraries. Each is a header of primitives in C++ and a file written in Genesis, which is loaded like the standard library: named before your own files, or with `load`.

- **System** (`src/system.h`, `src/system.gen`): whole files as text, as values or as bytes (`read-text`, `write-file`, `read-raw`), text (`split`, `numbers`, `parse`, `repr`), folders and paths (`list-dir`, `find-files`, `make-dir`, `remove`), tables (`read-csv`, `write-csv`) and the process (`args`, `getenv`, `exit`, `clock`, `date`, `run`). Every failure is an error message; nothing is replaced or removed without being asked.
- **Signals** (`src/dsp.h`, `src/dsp.gen`): wav files of any number of channels, the Fourier transform of any length, filters, convolution and its inverse, resampling, generators, windows, envelopes and a phase vocoder that changes length, pitch and formants apart, and morphs two sounds (`pvoc`, `morph`, `whiten`). A signal is an array, or a list of arrays for several channels, and every function takes either.

```sh
./genesis src/system.gen examples/system_examples.gen    # the tour of the system library
./genesis src/dsp.gen examples/dsp_examples.gen          # the tour of the signal library: writes dsp-example.wav
```

```
> load "dsp.gen"
> set w (read-wav "voice.wav")                       # (rate channel ...)
> write-wav "slow.wav" (at w 0) (pvoc (slice w 1) 2 1 1)    # twice as long, the same pitch
```

## Learning the language

- **[examples/tutorial.gen](examples/tutorial.gen)** is a tour of the whole language as a runnable file, with the output of each line in a comment. Run it with `./genesis src/stdlib.gen examples/tutorial.gen`.
- **[examples/system_examples.gen](examples/system_examples.gen)** and **[examples/dsp_examples.gen](examples/dsp_examples.gen)** do the same for the two libraries.
- **Short programs on one subject each**, in [examples](examples), converted from the examples of Musil. Each loads the libraries it needs, so from the root of the repository `./genesis examples/filters.gen` is enough; a sound of your own goes after `--`, as in `./genesis examples/filters.gen -- my.wav`.
  - The language: `hello`, `if`, `while`, `math`, `procs`, `arrays`, `strings`, `files`, `music_theory`.
  - Sound: `filters`, `reverb`, `stft`, `phase_vocoder`, `cross_synth`, `additive`, `onsets`, `features`. They read the sounds in [samples](samples) and write their results in `/tmp`.
- **The manual** explains the language step by step and ends with a reference of every form and function. Build it with `make docs`, which needs `python3` and `pdflatex` and writes `docs/Genesis_manual.pdf`. `make install` rebuilds it when both are present, and otherwise installs the manual that comes with the repository. The reference section is generated from the sources, so it always matches the interpreter.

## Editor support

The folder [editors/vscode](editors/vscode) holds syntax highlighting for VS Code. Copy it into the editor's extensions folder and restart:

```sh
cp -r editors/vscode ~/.vscode/extensions/genesis-language
```

## Using Genesis from C++

The interpreter is a header, and everything in it is in the namespace `genesis`:

```cpp
#include "genesis.h"                     // the core and both libraries; "core.h" alone is the language

genesis::Frame env;                      // the top-level variables
genesis::init(env);                      // creates the functions
genesis::load("stdlib.gen", env);       // optional: the standard library
genesis::load("my-file.gen", env);      // or: genesis::repl(env);
```

`load` throws a `std::exception` that carries the error message. A primitive is one entry in a table: its name, its signature and a function that receives the evaluated arguments. The table `prims` of `core.h` holds the built-in ones, `system_prims` and `dsp_prims` those of the libraries; `genesis::add(env, table)` gives an interpreter those of a table of your own.

A host decides what a program may do: `run` is refused until the host sets `genesis::allow_run`, `(args)` gives `genesis::script_args`, and `exit` never ends the host: it throws a `genesis::Exit`, which carries the code.

## Licence

(c) 2026 by Carmine-Emanuele Cella. Genesis is released under the BSD 2-Clause licence; see [LICENSE](LICENSE).
