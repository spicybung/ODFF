#include "Application.h"

#ifdef _WIN32
#include <shellapi.h>
#endif

int main(int argc, char** argv)
{
    Application application;

    if (!application.Initialize())
    {
        return 1;
    }

    std::vector<std::filesystem::path> paths;
#ifdef _WIN32
    int argumentCount = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (arguments != nullptr)
    {
        for (int index = 1; index < argumentCount; ++index)
        {
            paths.emplace_back(arguments[index]);
        }
        LocalFree(arguments);
    }
    (void)argc;
    (void)argv;
#else
    for (int index = 1; index < argc; ++index)
    {
        paths.push_back(std::filesystem::u8path(argv[index]));
    }
#endif
    application.OpenStartupFiles(paths);

    const int result = application.Run();
    application.Shutdown();
    return result;
}
