// carcer-game.exe: the host for the recompiled game.
//
// Started by `carcer run` (and the launcher) as
//
//   carcer-game.exe --elf <extracted disc>\<boot ELF>
//                   [--cd-image <disc image>] [--mc-root <memory card folder>]
//                   [--title <window title>]
//
// The disc's files are read from the ELF's folder (the extracted disc);
// sectors the runtime cannot map to a file are read from --cd-image, which is
// opened read-only. Memory card saves go to --mc-root.
//
// This file replaces PS2Recomp's src/main.cpp in the staged runtime.
// SPDX-License-Identifier: GPL-3.0-or-later

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#include <map>
#include <vector>
#endif
#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#if defined(PS2X_ENABLE_DEBUG_UI)
#include "ps2_debug_panel.h"
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <thread>

namespace
{
    struct Args
    {
        std::filesystem::path elf;
        std::filesystem::path cdImage;
        std::filesystem::path mcRoot;
        std::string title = "CARCER PROJECT";
    };

    [[noreturn]] void usage(const char *problem)
    {
        std::cerr << "carcer-game: " << problem << "\n"
                  << "usage: carcer-game --elf <boot ELF> [--cd-image <image>] [--mc-root <dir>] [--title <text>]\n"
                  << "Start the game with `carcer run` or the CARCER launcher.\n";
        std::_Exit(2);
    }

    Args parseArgs(int argc, char *argv[])
    {
        Args args;
        for (int i = 1; i < argc; ++i)
        {
            const std::string key = argv[i];
            if (i + 1 >= argc)
            {
                usage(("missing value for " + key).c_str());
            }
            const char *value = argv[++i];
            if (key == "--elf")
                args.elf = std::filesystem::u8path(value);
            else if (key == "--cd-image")
                args.cdImage = std::filesystem::u8path(value);
            else if (key == "--mc-root")
                args.mcRoot = std::filesystem::u8path(value);
            else if (key == "--title")
                args.title = value;
            else
                usage(("unknown option " + key).c_str());
        }
        if (args.elf.empty())
        {
            usage("--elf is required");
        }
        return args;
    }

    void logUnhandledException()
    {
        std::set_terminate([]()
                           {
            std::cerr << "[terminate] unhandled exception" << std::endl;
            if (const std::exception_ptr ep = std::current_exception())
            {
                try
                {
                    std::rethrow_exception(ep);
                }
                catch (const std::system_error &e)
                {
                    std::cerr << "[terminate] system_error " << e.code().value() << ": " << e.what() << std::endl;
                }
                catch (const std::exception &e)
                {
                    std::cerr << "[terminate] " << e.what() << std::endl;
                }
                catch (...)
                {
                    std::cerr << "[terminate] non-standard exception" << std::endl;
                }
            }
            std::abort(); });
    }
}

int main(int argc, char *argv[])
{
    logUnhandledException();
    // Unbuffered, so the launcher and logs see output as it happens.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::cout << std::unitbuf;
    const Args args = parseArgs(argc, argv);
    try
    {
        PS2Runtime runtime;
#if defined(PS2X_ENABLE_DEBUG_UI)
        PS2DebugPanel debugPanel;
        runtime.setDebugUiCallbacks(
            [](PS2Runtime &, void *panel)
            { static_cast<PS2DebugPanel *>(panel)->initialize(); },
            [](PS2Runtime &rt, void *panel)
            { static_cast<PS2DebugPanel *>(panel)->draw(rt); },
            [](PS2Runtime &, void *panel)
            { static_cast<PS2DebugPanel *>(panel)->shutdown(); },
            &debugPanel);
#endif
        if (!runtime.initialize(args.title.c_str()))
        {
            std::cerr << "carcer-game: the runtime failed to start" << std::endl;
            std::_Exit(1);
        }
        if (!runtime.loadELF(args.elf.string()))
        {
            std::cerr << "carcer-game: failed to load " << args.elf.string() << std::endl;
            std::_Exit(1);
        }

        // loadELF points every root at the ELF's folder; move the memory
        // cards and add the image for raw sector reads.
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        if (!args.mcRoot.empty())
        {
            std::error_code ec;
            std::filesystem::create_directories(args.mcRoot, ec);
            paths.mcRoot = args.mcRoot;
        }
        if (!args.cdImage.empty())
        {
            paths.cdImage = args.cdImage;
        }
        PS2Runtime::setIoPaths(paths);
        const PS2Runtime::IoPaths &now = PS2Runtime::getIoPaths();
        std::cout << "[carcer] disc files: " << now.cdRoot.string() << "\n"
                  << "[carcer] disc image: " << (now.cdImage.empty() ? "(none)" : now.cdImage.string()) << "\n"
                  << "[carcer] memory cards: " << now.mcRoot.string() << std::endl;

        // Debugging aid: CARCER_RAM_DUMP=<seconds> writes the 32 MB of EE RAM
        // to carcer-ram.bin (beside the game, in the cache) after that long.
        if (const char *delay = std::getenv("CARCER_RAM_DUMP"))
        {
            const long seconds = std::strtol(delay, nullptr, 10);
            std::thread([&runtime, seconds]
                        {
                std::this_thread::sleep_for(std::chrono::seconds(seconds > 0 ? seconds : 30));
                std::ofstream out("carcer-ram.bin", std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char *>(runtime.memory().getRDRAM()), PS2_RAM_SIZE);
                std::cout << "[carcer] wrote carcer-ram.bin" << std::endl; })
                .detach();
        }

        // Debugging aid: CARCER_TRACE_THREADS=<seconds> prints every EE thread's
        // state, priority, PC and wait reason at that interval.
        if (const char *every = std::getenv("CARCER_TRACE_THREADS"))
        {
            const long seconds = std::strtol(every, nullptr, 10);
            std::thread([&runtime, seconds]
                        {
                for (;;)
                {
                    std::this_thread::sleep_for(std::chrono::seconds(seconds > 0 ? seconds : 5));
                    const EeKernelSnapshot snap = runtime.eeScheduler().snapshot();
                    std::cout << "[carcer threads] cycle=" << snap.eeCycle << " running=" << snap.runningThreadId << "\n";
                    for (const EeThreadSnapshot &t : snap.threads)
                        std::cout << "  thread " << t.id << " status=" << static_cast<int>(t.status)
                                  << " prio=" << t.currentPriority << " pc=0x" << std::hex << t.pc << " ra=0x" << t.ra
                                  << std::dec << " wait=" << static_cast<int>(t.waitReason) << " waitId=" << t.waitId << "\n";
                    for (const EeSemaphoreSnapshot &sem : snap.semaphores)
                        if (sem.waiters)
                            std::cout << "  sema " << sem.id << " count=" << sem.count << " waiters=" << sem.waiters << "\n";
                    std::cout << std::flush;
                } })
                .detach();
        }

#if defined(_WIN32)
        // Debugging aid: CARCER_PROFILE=<seconds> samples every other thread's
        // instruction pointer each millisecond after a warm-up (CARCER_PROFILE_DELAY,
        // default 30 s) and prints
        // the busiest functions per thread.
        if (const char *profile = std::getenv("CARCER_PROFILE"))
        {
            const long seconds = std::strtol(profile, nullptr, 10);
            const char *delayText = std::getenv("CARCER_PROFILE_DELAY");
            const long delay = delayText ? std::strtol(delayText, nullptr, 10) : 30;
            std::thread([seconds, delay]
                        {
                std::this_thread::sleep_for(std::chrono::seconds(delay));
                HANDLE process = GetCurrentProcess();
                SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
                SymInitialize(process, nullptr, TRUE);
                const DWORD self = GetCurrentThreadId();
                std::map<DWORD, std::map<DWORD64, unsigned>> hits;
                const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds > 0 ? seconds : 10);
                while (std::chrono::steady_clock::now() < end)
                {
                    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
                    THREADENTRY32 te{};
                    te.dwSize = sizeof(te);
                    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
                    {
                        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == self)
                            continue;
                        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
                        if (!t)
                            continue;
                        if (SuspendThread(t) != static_cast<DWORD>(-1))
                        {
                            CONTEXT c{};
                            c.ContextFlags = CONTEXT_CONTROL;
                            if (GetThreadContext(t, &c))
                                ++hits[te.th32ThreadID][c.Rip];
                            ResumeThread(t);
                        }
                        CloseHandle(t);
                    }
                    CloseHandle(snap);
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                {
                    // Raw samples as module offsets, to resolve against the linker map
                    // (carcer-game.map) when the build has no debug symbols.
                    const auto base = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
                    std::ofstream raw("carcer-profile.tsv");
                    for (auto &[tid, rips] : hits)
                        for (auto &[rip, n] : rips)
                            raw << tid << '\t' << std::hex << (rip - base) << std::dec << '\t' << n << '\n';
                }
                for (auto &[tid, rips] : hits)
                {
                    std::map<std::string, unsigned> byName;
                    unsigned total = 0;
                    for (auto &[rip, n] : rips)
                    {
                        alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
                        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buf);
                        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                        sym->MaxNameLen = 255;
                        DWORD64 disp = 0;
                        byName[SymFromAddr(process, rip, &disp, sym) ? std::string(sym->Name) : "?"] += n;
                        total += n;
                    }
                    std::vector<std::pair<unsigned, std::string>> top;
                    for (auto &[name, n] : byName)
                        top.emplace_back(n, name);
                    std::sort(top.rbegin(), top.rend());
                    std::cout << "[carcer profile] thread " << tid << ": " << total << " samples\n";
                    for (size_t i = 0; i < top.size() && i < 15; ++i)
                        std::cout << "  " << (100.0 * top[i].first / total) << "% " << top[i].second << "\n";
                }
                std::cout << std::flush; })
                .detach();
        }
#endif

        runtime.run();
        std::cout.flush();
        std::cerr.flush();
        std::_Exit(0);
    }
    catch (const std::exception &e)
    {
        std::cerr << "carcer-game: fatal: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "carcer-game: fatal: unknown exception" << std::endl;
    }
    std::cout.flush();
    std::cerr.flush();
    std::_Exit(1);
}
