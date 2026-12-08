// A JSON file that is read once and written back whole.
//
// Mixbar has two (see Services in features/feature.h): settings.json holds what the user chose,
// state.json what the program has to remember (which panels are open and where, what a Solo muted).
// UI thread only.
#pragma once

#include <string>

#include "core/json.h"

namespace mixbar {

class Store {
public:
    // Reads the file. A missing file is an empty object. A file that cannot be parsed is renamed to
    // <name>.bad, so that nothing written later destroys what its owner may want to repair, and the
    // store starts empty. A file that is there but cannot be opened is left alone: the store starts
    // empty and Save does nothing. Returns false in these last two cases.
    bool Load(const std::wstring& path);

    const json::Value& Root() const { return root_; }
    // A top-level object of its own for each feature; created empty when missing.
    json::Value& Section(std::wstring_view name);

    // Writes the file now, through a temporary one, so that a crash or a power cut leaves the old
    // file or the new one and never half of one. Nothing is written when nothing changed. Call it
    // when a change is complete (a drag has ended, a switch was flipped), not while it goes on.
    bool Save();

private:
    std::wstring path_;
    std::string written_;    // what the file holds
    bool unreadable_ = false;  // there is a file we never saw the contents of
    json::Value root_ = json::Value::Object();
};

}  // namespace mixbar
