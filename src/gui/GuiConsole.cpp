#include "gui/Gui.hpp"

#include <iostream>

namespace ytdl::gui {

int run() {
    std::cout << "Nie skompilowano GUI dla tej konfiguracji. "
                 "Uzyj opcji CLI --help.\n";
    return 1;
}

} // namespace ytdl::gui
