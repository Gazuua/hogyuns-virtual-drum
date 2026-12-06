#include "CommandLine.h"

#include <algorithm>

namespace
{

/** 창 없이(--mousecheck는 작은 검사 창으로) 한 가지 일만 하고 끝나는 도구·검사 옵션. */
constexpr const char* toolOptions[] = { "--loudness", "--video", "--makescore", "--scorevideo", "--scoresheet", "--coretests", "--mousecheck", "--selftest",
                                        "--screenshot" };

/** 평소처럼 켤 때도 쓰는 옵션. */
constexpr const char* windowOptions[] = { "--theme", "--keymap" };

} // namespace

juce::File findDataRoot (bool* found)
{
    const auto exeFolder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    auto folder = exeFolder;

    for (int depth = 0; depth < 8; ++depth)
    {
        if (folder.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json").existsAsFile())
        {
            if (found != nullptr)
                *found = true;

            return folder;
        }

        const auto parent = folder.getParentDirectory();

        if (parent == folder)
            break;

        folder = parent;
    }

    if (found != nullptr)
        *found = false;

    return exeFolder;
}

bool hasToolOption (const juce::StringArray& args)
{
    return std::any_of (std::begin (toolOptions), std::end (toolOptions), [&args] (const char* option) { return args.contains (option); });
}

juce::String findUnknownOption (const juce::StringArray& args)
{
    if (hasToolOption (args))
        return {};

    for (const auto& arg : args)
        if (arg.startsWith ("--") && std::none_of (std::begin (windowOptions), std::end (windowOptions), [&arg] (const char* option) { return arg == option; }))
            return arg;

    return {};
}

juce::File resolvePath (const juce::String& path)
{
    if (path.trim().isEmpty())
        return {};

    return juce::File::getCurrentWorkingDirectory().getChildFile (path);
}
