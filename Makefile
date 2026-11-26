CXX = g++
CXXFLAGS = -std=c++17 -Wall -O2

PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
HOMEDIR = $(USER)/.genesis

all: genesis

genesis: src/genesis.cpp src/genesis.h
	$(CXX) $(CXXFLAGS) src/genesis.cpp -o genesis

install: genesis
	install -d $(BINDIR) $(HOMEDIR)
	install -m 755 genesis $(BINDIR)/genesis
	install -m 644 src/prelude.lisp $(HOMEDIR)/prelude.lisp
	
uninstall: genesis
	rm -f $(BINDIR)/genesis
	rm -rf $(HOMEDIR)

clean: 
	rm -f genesis

PHONY: all clean install uninstall