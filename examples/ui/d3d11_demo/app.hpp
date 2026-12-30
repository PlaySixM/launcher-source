// Entry point of the off-screen demo, independent of how the process starts (a plain
// executable, or a CEF sandbox bootstrap client DLL; see main.cpp).
#pragma once

#include <string>
#include <vector>

namespace demo {
int run_demo(const std::vector<std::wstring>& args);
}
