// The parsers of the helper, with the static functions of the .cpp files.
// Nothing here runs bcdedit or needs elevation.
#include "../src/helper.cpp"
#include "../src/wimg.cpp"
#include "check.h"
#include <shellapi.h>

using namespace wimsmith;

void HelperTests()
{
    // bcdedit /enum {bootmgr} /v: a list goes on in the lines below its name
    std::vector<wstring> lines = SplitLines(
        L"Windows Boot Manager\r\n--------------------\r\n"
        L"identifier              {9dea862c-5cdd-4e70-acc1-f32b344d4795}\r\n"
        L"bootsequence            {aaa}\r\n"
        L"                        {bbb}\r\n"
        L"timeout                 30\r\n"
        L"                        not a value of bootsequence\r\n");
    std::vector<wstring> seq = BcdValue(lines, L"bootsequence");
    CHECK(seq.size() == 2 && seq[0] == L"{aaa}" && seq[1] == L"{bbb}");
    CHECK(BcdValue(lines, L"description").empty());

    // a "\" at the end of a value does not eat the closing quote
    for (const wchar_t* v : { L"", L"plain name", L"ends in \\", L"two \\\\", L"C:\\a b\\boot.wim" })
    {
        int n = 0;
        LPWSTR* a = CommandLineToArgvW((L"bcdedit /d " + BcdArg(v) + L" /device").c_str(), &n);
        CHECK(n == 4 && wstring(a[2]) == v && wstring(a[3]) == L"/device");
        LocalFree(a);
    }

    const wstring xml = L"<IMAGE INDEX=\"1\"><NAME> A &amp;lt; B &amp; C </NAME><EMPTY></EMPTY><OPEN>x";
    CHECK(wg::Tag(xml, L"NAME") == L"A &lt; B & C");
    CHECK(wg::Tag(xml, L"EMPTY").empty() && wg::Tag(xml, L"OPEN").empty() && wg::Tag(xml, L"NONE").empty());
}
