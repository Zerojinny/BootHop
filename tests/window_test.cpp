// The boot list file, the header check and job.ini. The list is the one next
// to the test exe (obj\tests), not the one of BootHop.
#include "../src/ramboot.cpp"
#include "../src/bootlist.cpp"
#include "check.h"

using namespace wimsmith;

static HANDLE Lock(const wstring& f) { return CreateFileW(f.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); }

void WindowTests()
{
    // the list: saved and read, and an error instead of "empty" when it is in use
    wstring error;
    std::vector<wstring> files = { L"D:\\a.wim", L"D:\\\xD55C\xAE00.vhdx" };
    CHECK(SaveList(files).empty() && LoadList(error) == files && error.empty());
    HANDLE h = Lock(ListFile());
    CHECK(h != INVALID_HANDLE_VALUE);
    CHECK(LoadList(error).empty() && !error.empty());
    CHECK(!SaveList({ L"D:\\other.wim" }).empty());   // not replaced
    CloseHandle(h);
    error.clear();
    CHECK(LoadList(error) == files && error.empty() && !FileExists(ListFile() + L".new"));
    DeleteFileW(ListFile().c_str());
    CHECK(LoadList(error).empty() && error.empty());     // no list yet is no error

    // the header: right, wrong, short, empty, and in use
    struct { const wchar_t* name; std::string data; const wchar_t* key; } cases[] = {
        { L"t.wim", std::string("MSWIM\0\0\0rest", 12), nullptr }, { L"t.wim", "something else", L"rb.bad_header" },
        { L"t.wim", "MS", L"rb.bad_header" }, { L"t.wim", "", L"rb.empty_file" },
        { L"t.vhdx", "vhdxfile....", nullptr }, { L"t.vhd", std::string(600, 'x') + "conectix" + std::string(504, 'x'), nullptr },
        { L"t.vhd", "conectix", L"rb.bad_header" }, { L"t.vhd", std::string(600, 'x'), L"rb.bad_header" } };
    for (const auto& c : cases)
    {
        wstring f = Combine(ExeDir(), c.name);
        CHECK(WriteBytes(f, c.data));
        CHECK(HeaderProblem(f) == (c.key ? L::F(c.key, f, TypeName(f)) : wstring()));
        h = Lock(f);
        if (!c.data.empty()) CHECK(HeaderProblem(f) == L::F(L"fd.read_failed", f, ErrorMessage(ERROR_SHARING_VIOLATION)));
        CloseHandle(h);
        DeleteFileW(f.c_str());
    }

    // the child of a VHD: its name, the Run value, and a real one on a small
    // parent (no elevation, nothing attached)
    CHECK(ChildPath(L"D:\\a b\\win.11.vhdx") == L"D:\\a b\\win.11.boothop.vhdx");
    CHECK(IsChild(L"D:\\x.BootHop.VHD") && !IsChild(L"D:\\x.vhd") && !IsChild(L"D:\\boothop.vhd") && !IsChild(L"D:\\x.boothop.wim"));
    Scheduled s = ParseCleanup(L"\"C:\\p q\\BootHop.exe\" --cleanup \"D:\\a b\\x.boothop.vhdx\" 123 456");
    CHECK(s.file == L"D:\\a b\\x.boothop.vhdx" && s.boot == 123 && s.volume == L"456");
    CHECK(ParseCleanup(L"").file.empty() && ParseCleanup(L"\"x.exe\" --cleanup \"D:\\mine.vhdx\" 1 2").file.empty());
    HMODULE vd = LoadLibraryW(L"virtdisk.dll");
    auto create = (decltype(&CreateVirtualDisk))GetProcAddress(vd, "CreateVirtualDisk");
    for (const wchar_t* ext : { L".vhd", L".vhdx" })
    {
        wstring parent = Combine(ExeDir(), wstring(L"parent") + ext), child = ChildPath(parent);
        DeleteFileW(parent.c_str());
        DeleteFileW(child.c_str());
        VIRTUAL_STORAGE_TYPE st = { (ULONG)(wcslen(ext) == 4 ? VIRTUAL_STORAGE_TYPE_DEVICE_VHD : VIRTUAL_STORAGE_TYPE_DEVICE_VHDX), VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT };
        CREATE_VIRTUAL_DISK_PARAMETERS p = {};
        p.Version = CREATE_VIRTUAL_DISK_VERSION_2;
        p.Version2.MaximumSize = 16 << 20;
        p.Version2.SectorSizeInBytes = 512;
        HANDLE v = nullptr;
        CHECK(create(&st, parent.c_str(), VIRTUAL_DISK_ACCESS_NONE, nullptr, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &p, nullptr, &v) == ERROR_SUCCESS);
        if (v) CloseHandle(v);
        std::string before, after;
        CHECK(ReadBytes(parent, before) && !before.empty());
        CHECK(CreateChild(parent, child).empty() && HeaderProblem(child).empty());
        CHECK(!CreateChild(parent, child).empty());      // one that is there is not replaced
        CHECK(ReadBytes(parent, after) && after == before);
        CHECK(DeleteFileW(child.c_str()) && DeleteFileW(parent.c_str()));
        CHECK(!CreateChild(parent, child).empty() && !FileExists(child));   // no parent
    }

    // a line break in an image name adds no line to job.ini
    CHECK(JobText({ { L"mode", L"ramboot" }, { L"name", L"x\r\nmode = cancel" } }) == L"mode = ramboot\r\nname = xmode = cancel\r\n");
}
