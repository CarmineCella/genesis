// genesis.cpp 
//

#include "genesis.h"
#include <iostream>
#include <stdexcept>

using namespace std;

int main(int argc, char** argv) {
    Frame env;  // the top-level variables, shared by every file and the REPL
    try {
        init(env);
        for (int i = 1; i < argc; i++) load(argv[i], env);
    } catch (exception& e) {
        std::cout << "error: " << e.what() << '\n';
        return 1;
    }
    if (argc == 1) {
		cout << "[genesis, v0.1]" << endl << endl;
		repl(env);
	}
}

// eof

