#include <windows.h>

#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "core/json.h"
#include "core/store.h"
#include "posted.h"

using namespace mixbar;

TEST(JsonReadsWhatItWrites) {
    json::Value v = json::Value::Object();
    v.Set(L"name", L"波形 \"1\"\\\n\t\x01");
    v.Set(L"on", true);
    v.Set(L"x", -12.25);
    v.Set(L"nothing", json::Value());
    v.At(L"list").Append(1);
    v.At(L"list").Append(json::Value::Object()).Set(L"emoji", L"\U0001F3B5");
    v.Set(L"empty", json::Value::Array());
    const std::string text = json::Dump(v);
    const auto back = json::Parse(text);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(json::Dump(*back) == text);
    CHECK((*back)[L"name"].AsString() == L"波形 \"1\"\\\n\t\x01");
    CHECK((*back)[L"list"].Items()[1][L"emoji"].AsString() == L"\U0001F3B5");
    CHECK((*back)[L"x"].AsNumber() == -12.25);
    CHECK(back->Members().front().first == L"name");
}

TEST(JsonRefusesWhatIsNotJson) {
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "{a:1}", "01", "1.", "+1", "nan", "\"a", "\"\\x\"", "\"\\u12g4\"",
                            "\"\xff\"", "\"a\nb\"", "true false", "1e999"})
        CHECK(!json::Parse(bad));
    CHECK(!json::Parse(std::string(100000, '[')));
    json::Failure failure;
    CHECK(!json::Parse("{\n\"a\": 1,\n\"b\" 2\n}", &failure));
    CHECK(failure.line == 3 && !failure.why.empty() && failure.before[L"a"].AsInt() == 1);
}

// A comma forgotten, a file cut off: what was there before that still counts.
TEST(JsonGivesWhatComesBeforeTheMistake) {
    const std::string whole = R"({"a": {"b": [1, {"c": "d", "e": 23}], "f": true}, "g": 456})";
    const auto before = [&](size_t length) {
        json::Failure failure;
        CHECK(!json::Parse(whole.substr(0, length), &failure));
        return failure.before;
    };
    CHECK(before(0).IsNull() && before(1).IsObject());
    const json::Value inD = before(whole.find("d\"") + 1);  // the text is not closed
    CHECK(inD[L"a"][L"b"].Items().size() == 2 && inD[L"a"][L"b"].Items()[1].Members().empty());
    const json::Value in23 = before(whole.find("23") + 1);  // 2 would be wrong
    CHECK(in23[L"a"][L"b"].Items()[1][L"c"].AsString() == L"d" && !in23[L"a"][L"b"].Items()[1].Find(L"e"));
    const json::Value inTrue = before(whole.find("true") + 2);
    CHECK(inTrue[L"a"][L"b"].Items()[1][L"e"].AsInt() == 23 && !inTrue[L"a"].Find(L"f"));
    CHECK(before(whole.size() - 1)[L"a"][L"f"].AsBool() && !before(whole.size() - 1).Find(L"g"));
    for (size_t n = 0; n < whole.size(); ++n) before(n);

    json::Failure comma;
    CHECK(!json::Parse("{\"a\": 1 \"b\": 2}", &comma) && comma.before[L"a"].AsInt() == 1 && !comma.before.Find(L"b"));
}

TEST(JsonReadsEscapesAndAByteOrderMark) {
    const auto v = json::Parse("\xEF\xBB\xBF[\"\\u6ce2\\/\\ud83c\\udfb5\", 1.5e2, -0]");
    CHECK(v && v->Items()[0].AsString() == L"波/\U0001F3B5");
    CHECK(v && v->Items()[1].AsInt() == 150);
}

TEST(JsonLookupsFallBackWhenTheTypeIsWrong) {
    const auto v = json::Parse("{\"a\": \"text\", \"big\": 1e12}");
    CHECK(v && (*v)[L"a"].AsInt(7) == 7);
    CHECK(v && (*v)[L"missing"][L"deeper"].AsBool(true));
    CHECK(v && (*v)[L"big"].AsInt(3) == 3);
}

namespace {

std::wstring TempFile(const wchar_t* name) {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"mixbar-tests-" + std::to_wstring(GetCurrentProcessId()) + L"-" + name;
}

bool Exists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string ReadText(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

void WriteText(const std::wstring& path, const char* text) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    WriteFile(f, text, static_cast<DWORD>(strlen(text)), &n, nullptr);
    CloseHandle(f);
}

}  // namespace

TEST(StoreKeepsWhatWasSaved) {
    const std::wstring path = TempFile(L"store.json");
    Store a;
    CHECK(a.Load(path));
    a.Section(L"panels").Set(L"x", 10);
    CHECK(a.Save());
    Store b;
    CHECK(b.Load(path));
    CHECK(b.Root()[L"panels"][L"x"].AsInt() == 10);
    CHECK(!Exists(path + L".tmp"));
    DeleteFileW(path.c_str());
}

TEST(StoreUsesABrokenFileAsFarAsItGoesAndKeepsIt) {
    const std::wstring path = TempFile(L"broken.json");
    const char* const broken = "{\n  \"a\": 1,\n  \"b\": {\"c\": 2},\n  \"d\" 3\n}";
    WriteText(path, broken);
    Store s;
    CHECK(!s.Load(path));
    CHECK(s.Found() == Store::Trouble::Broken && s.BrokenLine() == 4);
    CHECK(s.Root()[L"a"].AsInt() == 1 && s.Root()[L"b"][L"c"].AsInt() == 2);
    // Where its owner will look for it, until there is something to write.
    CHECK(ReadText(path) == broken && !Exists(path + L".bak"));
    s.Section(L"b").Set(L"c", 5);
    CHECK(s.Save());
    CHECK(ReadText(path + L".bak") == broken);
    Store again;
    CHECK(again.Load(path) && again.Root()[L"b"][L"c"].AsInt() == 5);

    // The next one that is broken does not take the place of the first.
    WriteText(path, "");
    CHECK(!again.Load(path));
    WriteText(path, "[1]");
    CHECK(!again.Load(path) && again.Root().IsObject());
    again.Section(L"e");
    CHECK(again.Save());
    CHECK(ReadText(path + L".bak") == broken && ReadText(path + L".bak2") == "[1]");
    for (const wchar_t* end : {L"", L".bak", L".bak2"}) DeleteFileW((path + end).c_str());
}

// Somebody opens settings.json in an editor while Mixbar runs, and then flips a switch in a panel.
TEST(StoreDoesNotDestroyWhatWasEditedMeanwhile) {
    const std::wstring path = TempFile(L"edited.json");
    Store s;
    s.Load(path);
    s.Section(L"a").Set(L"x", 1);
    CHECK(s.Save());
    WriteText(path, "{\"mine\": true}");
    s.Section(L"a").Set(L"x", 2);
    CHECK(s.Save());
    CHECK(ReadText(path + L".bak") == "{\"mine\": true}");
    s.Section(L"a").Set(L"x", 3);
    CHECK(s.Save());
    CHECK(!Exists(path + L".bak2"));
    // Or deletes it, to start afresh.
    DeleteFileW(path.c_str());
    s.Section(L"a").Set(L"x", 4);
    CHECK(s.Save() && Exists(path) && !Exists(path + L".bak2"));
    for (const wchar_t* end : {L"", L".bak"}) DeleteFileW((path + end).c_str());
}

// A full disk and a folder that cannot be written look the same from here: the temporary file does not come about.
TEST(StoreSaysOnceThatChangesAreLostAndWritesThemLater) {
    const UiThread ui;
    const std::wstring path = TempFile(L"lost.json");
    DeleteFileW(path.c_str());
    int told = 0;
    unsigned long error = 0;
    Store s;
    s.Load(path);
    s.OnLost([&](unsigned long e) { ++told, error = e; });
    s.Section(L"a").Set(L"x", 1);
    CHECK(s.Save());
    CreateDirectoryW((path + L".tmp").c_str(), nullptr);
    for (int i = 2; i < 5; ++i) {
        s.Section(L"a").Set(L"x", i);
        s.SaveSoon();
        s.Finish();
    }
    HandlePosted();
    CHECK(told == 1 && error != 0);
    Store old;
    CHECK(old.Load(path) && old.Root()[L"a"][L"x"].AsInt() == 1);  // what there was is still there
    RemoveDirectoryW((path + L".tmp").c_str());
    s.Finish();
    CHECK(old.Load(path) && old.Root()[L"a"][L"x"].AsInt() == 4);
    HandlePosted();
    CHECK(told == 1);
    DeleteFileW(path.c_str());
}

TEST(StoreSavesSoonWhatItHeldWhenAsked) {
    const std::wstring path = TempFile(L"soon.json");
    DeleteFileW(path.c_str());
    {
        Store a;
        a.Load(path);
        for (int i = 1; i <= 50; ++i) {
            a.Section(L"panels").Set(L"x", i);
            a.SaveSoon();
        }
        a.Finish();
        Store b;
        CHECK(b.Load(path));
        CHECK(b.Root()[L"panels"][L"x"].AsInt() == 50);
        a.Section(L"panels").Set(L"x", 51);
        a.SaveSoon();
    }  // going away finishes it as well
    Store c;
    CHECK(c.Load(path));
    CHECK(c.Root()[L"panels"][L"x"].AsInt() == 51);
    CHECK(!Exists(path + L".tmp"));
    DeleteFileW(path.c_str());
}

// What has to be on the disk now is there when Save returns, and the older text that was waiting for its turn
// does not come after it.
TEST(StoreKeepsTheOrderOfSaveAndSaveSoon) {
    const std::wstring path = TempFile(L"order.json");
    DeleteFileW(path.c_str());
    Store a;
    a.Load(path);
    for (int i = 0; i < 20; ++i) {
        a.Section(L"panels").Set(L"x", i);
        a.SaveSoon();
        a.Section(L"solo").Set(L"muted", i);
        CHECK(a.Save());
        if (i % 2) a.Finish();
        Store b;
        CHECK(b.Load(path));
        CHECK(b.Root()[L"panels"][L"x"].AsInt(-1) == i && b.Root()[L"solo"][L"muted"].AsInt(-1) == i);
    }
    DeleteFileW(path.c_str());
}

TEST(StoreWithoutAFileWritesNothing) {
    Store s;
    s.Section(L"a").Set(L"b", 1);
    s.SaveSoon();
    s.Finish();
    CHECK(!s.Save());
    CHECK(!Exists(L".tmp"));
}

TEST(StoreNeverOverwritesAFileItCouldNotOpen) {
    const std::wstring path = TempFile(L"locked.json");
    WriteText(path, "{\"a\": 1}");
    HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Store s;
    CHECK(!s.Load(path, 0));
    CHECK(s.Found() == Store::Trouble::Locked);
    CloseHandle(lock);
    // Found says it all, right at the start. It would be wrong to say later that the folder cannot be written.
    const UiThread ui;
    int told = 0;
    s.OnLost([&](unsigned long) { ++told; });
    s.Section(L"b").Set(L"x", 1);
    s.SaveSoon();
    s.Finish();
    HandlePosted();
    CHECK(told == 0);
    s.Section(L"b");
    CHECK(!s.Save());
    Store again;
    CHECK(again.Load(path));
    CHECK(again.Root()[L"a"].AsInt() == 1);
    DeleteFileW(path.c_str());
}
