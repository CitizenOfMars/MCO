#include "ConsoleManager.h"

#include <cstdlib>
#include <ctime>

int main() {
    // Without this the "random" instruction mix and rolled process memory sizes
    // are identical on every run.
    std::srand(static_cast<unsigned>(std::time(nullptr)));

    ConsoleManager cm;
    cm.run();
    return 0;
}
