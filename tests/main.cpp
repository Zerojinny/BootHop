#include "../src/lang.h"
#include "../src/settings.h"
#include "check.h"

int failures = 0;
void HelperTests();
void WindowTests();

int main()
{
    L::Init(wimsmith::ExeDir());   // obj\tests\lang: a copy of lang\ (test.bat)
    L::Load(L"en");
    CHECK(L::Problems.empty());
    HelperTests();
    WindowTests();
    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
