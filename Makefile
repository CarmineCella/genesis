CXX ?= c++
CXXFLAGS = -std=c++17 -Wall -O2

PREFIX ?= /usr/local
BINDIR = $(DESTDIR)$(PREFIX)/bin

REAL_USER := $(if $(SUDO_USER),$(SUDO_USER),$(shell id -un))
HOMEDIR := $(shell eval echo ~$(REAL_USER))/.genesis

# The version is the VERSION defined in the main program
VERSION := $(shell sed -n 's/^.define VERSION "\([^"]*\)".*/\1/p' src/genesis.cpp)
MANUAL = docs/Genesis_manual.pdf
LATEX = pdflatex -interaction=nonstopmode -halt-on-error -jobname=Genesis_manual '\def\genesisversion{$(VERSION)}\input{Genesis_manual.tex}'

all: genesis

genesis: src/genesis.cpp src/genesis.h
	$(CXX) $(CXXFLAGS) src/genesis.cpp -o genesis

install: genesis docs
	install -d "$(BINDIR)" "$(HOMEDIR)"
	install -m 755 genesis "$(BINDIR)/genesis"
	install -m 644 src/stdlib.lisp "$(HOMEDIR)/stdlib.lisp"
	install -m 644 $(MANUAL) "$(HOMEDIR)/Genesis_manual.pdf"
	@if [ -n "$(SUDO_USER)" ]; then chown -R "$(SUDO_USER)" "$(HOMEDIR)"; fi

uninstall:
	rm -f "$(BINDIR)/genesis"
	rm -f "$(HOMEDIR)/stdlib.lisp" "$(HOMEDIR)/Genesis_manual.pdf"
	-rmdir "$(HOMEDIR)" 2>/dev/null || true

# The manual: reference.tex is written from the sources, then LaTeX runs twice for the table of contents.
# Under sudo (make install) what is written in docs is given back to the user.
docs: $(MANUAL)

docs/reference.tex: $(wildcard src/*.h src/*.lisp) docs/reference.py
	python3 docs/reference.py $(wildcard src/*.h src/*.lisp) > $@.tmp && mv $@.tmp $@
	@if [ -n "$(SUDO_USER)" ]; then chown "$(SUDO_USER)" $@; fi

$(MANUAL): docs/Genesis_manual.tex docs/reference.tex src/genesis.cpp
	cd docs && $(LATEX) >/dev/null && $(LATEX) >/dev/null || { tail -n 30 Genesis_manual.log; exit 1; }
	@if [ -n "$(SUDO_USER)" ]; then chown "$(SUDO_USER)" docs/Genesis_manual.*; fi

# The core is tested alone; the standard library with itself loaded first
test: genesis
	cd tests && ../genesis core_test.lisp && ../genesis ../src/stdlib.lisp stdlib_test.lisp

clean:
	rm -f genesis docs/reference.tex docs/reference.tex.tmp $(MANUAL)
	rm -f $(addprefix docs/Genesis_manual.,aux log out toc)

.PHONY: all clean install uninstall docs test