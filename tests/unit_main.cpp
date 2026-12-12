#include "test.h"
#include <iostream>
std::vector<Test>& registry() { static std::vector<Test> tests; return tests; }
int main() {
    int failures = 0;
    for (const auto& test: registry()) {
        try { test.second(); std::cout << "PASS " << test.first << '\n'; }
        catch (const std::exception& error) { ++failures; std::cerr << "FAIL " << test.first << " " << error.what() << '\n'; }
    }
    std::cout << registry().size() << " tests, " << failures << " failures\n";
    return failures ? 1 : 0;
}
