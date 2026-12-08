// A JSON file that is read once and written back whole.
//
// Mixbar has two (see Services in features/feature.h): settings.json holds what the user chose,
// state.json what the program has to remember (which panels are open and where, what a Solo muted).
// UI thread only.
#pragma once

#include <memory>
#include <string>

#include "core/json.h"

namespace mixbar {

class Store {
public:
    Store();
    ~Store();  // finishes what SaveSoon began
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    // Reads the file. A missing file is an empty object. A file that cannot be parsed is renamed to
    // <name>.bad, so that nothing written later destroys what its owner may want to repair, and the
    // store starts empty. A file that is there but cannot be opened is left alone: the store starts
    // empty and Save does nothing. Returns false in these last two cases.
    bool Load(const std::wstring& path);

    const json::Value& Root() const { return root_; }
    // A top-level object of its own for each feature; created empty when missing.
    json::Value& Section(std::wstring_view name);

    // Writes the file now, through a temporary one, so that a crash or a power cut leaves the old
    // file or the new one and never half of one. Nothing is written when nothing changed. It waits for the
    // disk, normally 5 ms and on a busy machine many times that, so it is for what has to be on the disk
    // before the next step is taken. Call it when a change is complete, not while it goes on.
    bool Save();

    // For everything else (a panel was moved, a switch was flipped): the file will hold what the store holds
    // at this moment, or something newer, in a fraction of a second. Another thread writes it, and changes
    // in quick succession are written once. A Save in the meantime writes these changes too, and
    // nothing older ever overwrites it.
    void SaveSoon();
    // Waits until what SaveSoon promised is on the disk. Before the process ends.
    void Finish();

private:
    struct Writer;
    std::unique_ptr<Writer> writer_;
    json::Value root_ = json::Value::Object();
};

}  // namespace mixbar
