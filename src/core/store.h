// A JSON file that is read once and written back whole.
//
// Mixbar has two (see Services in features/feature.h): settings.json holds what the user chose,
// state.json what the program has to remember (which panels are open and where, what a Solo muted).
// UI thread only.
#pragma once

#include <functional>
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

    // What Load may come upon besides a file that is as it should be, or none.
    enum class Trouble {
        None,
        Broken,  // from BrokenLine on it makes no sense; the store has what comes before that
        Locked,  // it is there but cannot be opened; the store is empty and never writes it
    };

    // Reads the file; a missing one is an empty object. One that somebody else has to themselves is tried again
    // for `patience` milliseconds: right after logging on, virus scanners and backups do that. Returns whether there
    // was no trouble.
    bool Load(const std::wstring& path, unsigned patience = 500);
    Trouble Found() const { return found_; }
    int BrokenLine() const { return brokenLine_; }

    const json::Value& Root() const { return root_; }
    // A top-level object of its own for each feature; created empty when missing.
    json::Value& Section(std::wstring_view name);
    // A top-level value that is not an object, such as settings.json's "language".
    void Set(std::wstring_view name, json::Value value);

    // Writes the file now, through a temporary one, so that a crash or a power cut leaves the old
    // file or the new one and never half of one. Nothing is written when nothing changed. It waits for the
    // disk, normally 5 ms and on a busy machine many times that, so it is for what has to be on the disk
    // before the next step is taken. Call it when a change is complete, not while it goes on.
    //
    // Only what this store has read or written itself is ever replaced. A file that was broken, or that somebody has
    // edited since, is copied to <name>.bak first (.bak2 and so on when there is one), so that nothing of what its
    // owner wrote is lost.
    bool Save();

    // For everything else (a panel was moved, a switch was flipped): the file will hold what the store holds
    // at this moment, or something newer, in a fraction of a second. Another thread writes it, and changes
    // in quick succession are written once. A Save in the meantime writes these changes too, and
    // nothing older ever overwrites it.
    void SaveSoon();
    // Waits until what SaveSoon promised is on the disk. Before the process ends.
    void Finish();
    // Called on the UI thread when what SaveSoon promised could not be written, with the error. Once, until
    // something is written again. The changes are tried again with the next ones, and by Finish.
    void OnLost(std::function<void(unsigned long error)> lost);

private:
    struct Writer;
    std::unique_ptr<Writer> writer_;
    json::Value root_ = json::Value::Object();
    Trouble found_ = Trouble::None;
    int brokenLine_ = 0;
};

}  // namespace mixbar
