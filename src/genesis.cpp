// genesis.cpp 
// (c) 2026 by Carmine-Emanuele Cella

#include "genesis.h"
#include <iostream>
#include <stdexcept>

#define VERSION "0.1"  // shown by the REPL; make docs reads it from this line for the manual

using namespace std;

int main(int argc, char** argv) {
    genesis::Frame env;  // the top-level variables, shared by every file and the REPL
    try {
        genesis::init(env);
        for (int i = 1; i < argc; i++) genesis::load(argv[i], env);
    } catch (exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    if (argc == 1) {
		cout << "[genesis, v" VERSION "]" << endl << endl;
		genesis::repl(env);
	}
}

// eof

