#include "core/App.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        lc::App app;
        app.run();
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
