// core.hpp - what @@{app.name|comment} can do.
//
// Every ability is a plain function: named text values in, new text out; problems are
// thrown. commands() describes them, so the interface can list, document and call them.
// To add your own: write a function in core.cpp, then add an entry to the table there.
#pragma once
#include "util.hpp"

struct Param { std::string name, label, type, fallback; std::vector<std::string> choices; };
struct Command { std::string id, name, title, help; std::string (*run)(Args &); std::vector<Param> params; };

const std::vector<Command> &commands();
const Command *find_command(const std::string &id_or_name);
std::string run(const std::string &id, const Args &args);     // fills in defaults, then calls the ability
