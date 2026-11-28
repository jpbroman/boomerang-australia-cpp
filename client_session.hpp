#pragma once

#include "socket.hpp"

class ClientUi;

// Translates protocol frames into UI calls. Contains no console or GUI code.
int runClientSession(Socket& server, ClientUi& ui);
