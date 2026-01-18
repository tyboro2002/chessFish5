#pragma once

#include "Moves.h"
#include <iostream>

// Simple wrapper so other code can call the general test suite with a stable name
inline void run_General_Tests() {
	bool ok = RunGeneralMoveTests();
	if (ok) std::cout << "run_General_Tests: all tests passed\n";
	else std::cout << "run_General_Tests: some tests failed\n";
}
