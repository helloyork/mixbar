#include <windows.h>

#include <string>

#include "check.h"
#include "core/json.h"
#include "core/store.h"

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
    std::wstring error;
    CHECK(!json::Parse("{\n\"a\": 1,\n\"b\" 2\n}", &error));
    CHECK(error.starts_with(L"line 3:"));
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

TEST(StoreKeepsAFileItCannotParse) {
    const std::wstring path = TempFile(L"broken.json");
    WriteText(path, "{ \"a\": ");
    Store s;
    CHECK(!s.Load(path));
    CHECK(Exists(path + L".bad"));
    s.Section(L"b");
    CHECK(s.Save());
    CHECK(Exists(path));
    DeleteFileW(path.c_str());
    DeleteFileW((path + L".bad").c_str());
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
    CHECK(!s.Load(path));
    CloseHandle(lock);
    s.Section(L"b");
    CHECK(!s.Save());
    Store again;
    CHECK(again.Load(path));
    CHECK(again.Root()[L"a"].AsInt() == 1);
    DeleteFileW(path.c_str());
}
