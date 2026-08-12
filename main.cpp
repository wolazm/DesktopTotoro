#include "DesktopCompanion.hpp"

// ============================================================================
// Program Entry Point
// ============================================================================
int main() {
    DesktopCompanion app;

    if (!app.initialize()) {
        return -1;
    }

    app.run();
    return 0;
}