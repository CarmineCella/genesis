CXX ?= c++
CXXFLAGS = -std=c++17 -Wall -O2

PREFIX ?= /usr/local
BINDIR = $(DESTDIR)$(PREFIX)/bin

REAL_USER := $(if $(SUDO_USER),$(SUDO_USER),$(shell id -un))
HOMEDIR := $(shell eval echo ~$(REAL_USER))/.genesis

all: genesis

genesis: src/genesis.cpp src/genesis.h
	$(CXX) $(CXXFLAGS) src/genesis.cpp -o genesis

install: genesis
	install -d "$(BINDIR)" "$(HOMEDIR)"
	install -m 755 genesis "$(BINDIR)/genesis"
	install -m 644 src/prelude.lisp "$(HOMEDIR)/prelude.lisp"
	@if [ -n "$(SUDO_USER)" ]; then chown -R "$(SUDO_USER)" "$(HOMEDIR)"; fi

uninstall:
	rm -f "$(BINDIR)/genesis"
	rm -f "$(HOMEDIR)/prelude.lisp"
	-rmdir "$(HOMEDIR)" 2>/dev/null || true

clean:
	rm -f genesis

.PHONY: all clean install uninstall