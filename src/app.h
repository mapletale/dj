#pragma once
#include <QString>
#include <optional>

// Shared by the program and its tests. The same executable plays three parts: the jukebox,
// its librarian and its guard.
std::optional<int> runHelperRole(int argc, char **argv);
void setIdentity();
QString homeFolder(); // settings, catalogue, covers, log
