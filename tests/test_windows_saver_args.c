/* SPDX-License-Identifier: Apache-2.0 */
#include "../ports/windows/saver_args.h"
#include <assert.h>

int main(void)
{
    static const struct {
        const wchar_t *cmd;
        enum saver_mode mode;
        const wchar_t *args;
    } cases[] = {
        { L"", SAVER_CONFIG, L"" }, { L" \t", SAVER_CONFIG, L"" },
        { L"/c:123", SAVER_CONFIG, L"/c:123" }, { L"-C 123", SAVER_CONFIG, L"-C 123" },
        { L"/p 123", SAVER_PREVIEW, L"/p 123" }, { L"-P:123", SAVER_PREVIEW, L"-P:123" },
        { L"/s", SAVER_RUN, L"" }, { L" \t-S --display=1", SAVER_RUN, L" --display=1" },
        { L"--windowed", SAVER_ENGINE, L"--windowed" }, { L"/config", SAVER_ENGINE, L"/config" },
        { L"/", SAVER_ENGINE, L"/" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const wchar_t *args = cases[i].cmd;
        assert(saver_args(&args) == cases[i].mode);
        assert(!wcscmp(args, cases[i].args));
    }
    return 0;
}
