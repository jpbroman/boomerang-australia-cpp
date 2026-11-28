#pragma once

#include "socket.hpp"

// Runs the GTK4 client. Blocks until the game ends or the window is closed.
int runGuiClient(Socket server);
