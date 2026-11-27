CXX ?= c++
CXXFLAGS ?= -std=c++17 -Wall -O2
PDFLATEX ?= pdflatex

PREFIX ?= /usr/local
BINDIR = $(DESTDIR)$(PREFIX)/bin

REAL_USER := $(if $(SUDO_USER),$(SUDO_USER),$(shell id -un))
HOMEDIR := $(shell eval echo ~$(REAL_USER))/.genesis
OWN = @[ -z "$(SUDO_USER)" ] || chown -R "$(SUDO_USER)"   # under sudo, gives what was written back to the user

# The version is the VERSION defined in the main program
VERSION := $(shell sed -n 's/^.define VERSION "\([^"]*\)".*/\1/p' src/genesis.cpp)
MANUAL = docs/Genesis_manual.pdf
LATEX = $(PDFLATEX) -interaction=nonstopmode -halt-on-error -jobname=Genesis_manual '\def\genesisversion{$(VERSION)}\input{Genesis_manual.tex}'

# The libraries written in Genesis, installed beside the manual; and the sources the Reference is written from, in its
# order (genesis.h only includes the others, and genesis_cpp11.h is an experiment: neither is listed)
LIBS = $(wildcard src/stdlib.gen src/system.gen src/dsp.gen)
DOCUMENTED = src/core.h src/system.h src/dsp.h $(LIBS)

all: genesis

genesis: src/genesis.cpp src/genesis.h src/core.h src/system.h src/dsp.h
	$(CXX) $(CXXFLAGS) src/genesis.cpp -o genesis
	$(OWN) genesis

# The manual is rebuilt first where LaTeX and Python are present; without them the manual that is there is installed
install: genesis
	@if command -v $(PDFLATEX) >/dev/null && command -v python3 >/dev/null; then $(MAKE) --no-print-directory docs; \
	 else echo "$(PDFLATEX) or python3 not found: the manual is not rebuilt"; fi
	install -d "$(BINDIR)" "$(HOMEDIR)"
	install -m 755 genesis "$(BINDIR)/genesis"
	install -m 644 $(LIBS) "$(HOMEDIR)"
	@if [ -f $(MANUAL) ]; then echo install -m 644 $(MANUAL) "$(HOMEDIR)/Genesis_manual.pdf"; install -m 644 $(MANUAL) "$(HOMEDIR)/Genesis_manual.pdf"; \
	 else echo "no manual to install: build it with make docs"; fi
	$(OWN) "$(HOMEDIR)"

uninstall:
	rm -f "$(BINDIR)/genesis"
	rm -f $(addprefix "$(HOMEDIR)"/,$(notdir $(LIBS))) "$(HOMEDIR)/Genesis_manual.pdf"
	-rmdir "$(HOMEDIR)" 2>/dev/null || true

# The manual: reference.tex is written from the sources, then LaTeX runs twice for the table of contents
docs: $(MANUAL)

docs/reference.tex: $(DOCUMENTED) docs/reference.py
	python3 docs/reference.py $(DOCUMENTED) > $@.tmp && mv $@.tmp $@
	$(OWN) $@

$(MANUAL): docs/Genesis_manual.tex docs/reference.tex src/genesis.cpp
	cd docs && $(LATEX) >/dev/null && $(LATEX) >/dev/null || { tail -n 30 Genesis_manual.log; exit 1; }
	$(OWN) docs/Genesis_manual.*

# The core is tested alone; each library with its Genesis part loaded first. A test finds the files it loads beside itself.
# The system test reads the words after --, and starts genesis itself with run, which -x allows
test: genesis
	./genesis tests/core_test.gen
	./genesis src/stdlib.gen tests/stdlib_test.gen
	./genesis -x src/system.gen tests/system_test.gen -- one "two words"
	./genesis src/dsp.gen tests/dsp_test.gen

# The archive of a release, in dist: the program, the libraries, the manual, the examples and their sounds. Under
# macOS the program is built for both processors, which compiles it twice, and signed with the Developer ID found in
# the keychain; SIGN_ID=- signs it for this machine only. Under Linux it is linked statically, so that it does not
# depend on the libraries of the distribution. None of this is part of an ordinary build
OS := $(shell uname -s)
MACOS_MIN ?= 13.3
SIGN_ID ?= Developer ID Application
ifeq ($(OS),Darwin)
PLATFORM = macos-universal
DISTFLAGS = -arch arm64 -arch x86_64 -mmacosx-version-min=$(MACOS_MIN)
else
PLATFORM = linux-$(shell uname -m)
DISTFLAGS = -static
endif
DIST = genesis-$(VERSION)-$(PLATFORM)

dist: test
	rm -rf dist/$(DIST) dist/$(DIST).tar.gz
	mkdir -p dist/$(DIST)
	$(CXX) $(CXXFLAGS) $(DISTFLAGS) src/genesis.cpp -o dist/$(DIST)/genesis
ifeq ($(OS),Darwin)
	codesign --force --options runtime --timestamp --sign "$(SIGN_ID)" dist/$(DIST)/genesis
	codesign --verify --strict dist/$(DIST)/genesis
endif
	cp $(LIBS) $(MANUAL) LICENSE dist/$(DIST)
	cp -R examples samples dist/$(DIST)
	COPYFILE_DISABLE=1 tar -czf dist/$(DIST).tar.gz --exclude '*.tmp' --exclude '*-example.wav' -C dist $(DIST)
	$(OWN) dist
	@echo "dist/$(DIST).tar.gz"

# The manual itself stays: it is kept in the repository. To rebuild it: make -B docs
clean:
	rm -rf dist
	rm -f genesis docs/reference.tex docs/reference.tex.tmp
	rm -f $(addprefix docs/Genesis_manual.,aux log out toc)

.PHONY: all clean install uninstall docs test dist