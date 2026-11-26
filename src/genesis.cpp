// genesis.cpp -- the command-line program: runs files, or starts the REPL.
// (c) 2026 by Carmine-Emanuele Cella

#include "genesis.h"
#include <csignal>

#define VERSION "0.1"  // shown by the REPL; make docs reads it from this line for the manual

static const char* USAGE =
    "usage: genesis [-i] [file ...]\n"
    "  no file     starts the REPL\n"
    "  file ...    runs the files in order, then stops\n"
    "  -i          starts the REPL after running the files\n"
    "  -v, -h      prints the version, or this text\n";

// Ctrl-C stops a running computation, through the interpreter's hook, and goes back to the REPL.
// When nothing is running, or a first Ctrl-C has not been answered yet, it ends the program.
static volatile std::sig_atomic_t stop = 0;
static void interrupt(int) { if (genesis::depth == 0 || stop) std::_Exit(130); stop = 1; }
static bool stopped() { bool s = stop; stop = 0; return s; }

int main(int argc, char** argv) {
    bool interactive = argc == 1;
    for (int i = 1; i < argc; i++) {  // the options first, so that nothing has run when one of them is wrong
        std::string a = argv[i];
        if (a == "-i") interactive = true;
        else if (a == "-v") { std::cout << "genesis " VERSION "\n"; return 0; }
        else if (a == "-h") { std::cout << USAGE; return 0; }
        else if (a[0] == '-') { std::cerr << "genesis: unknown option " << a << '\n' << USAGE; return 2; }
    }
    if (std::signal(SIGINT, SIG_IGN) != SIG_IGN) std::signal(SIGINT, interrupt);  // stays ignored where the shell ignores it
    genesis::hook = stopped;

    genesis::Frame env;  // the top-level variables, shared by every file and the REPL
    try {
        genesis::init(env);
        for (int i = 1; i < argc; i++) if (argv[i][0] != '-') genesis::load(argv[i], env);
    } catch (std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    if (interactive) {
        std::cout << "[genesis, v" VERSION "]  (help) lists the functions, Ctrl-D leaves\n\n";
        genesis::repl(env);
    }
}

// eof
