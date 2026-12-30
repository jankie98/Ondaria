/*
    Sonora - modulo VST3 di prova che lascia un thread al lavoro dopo essere stato chiuso, come fa
    Vital con la sua grafica. Non contiene plugin: basta che l'host lo apra e lo chiuda.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <atomic>
#include <chrono>
#include <thread>

#ifdef _WIN32
 #define SONORA_EXPORT extern "C" __declspec (dllexport)
#else
 #define SONORA_EXPORT extern "C" __attribute__ ((visibility ("default")))
#endif

static std::atomic<int> threadsFinished { 0 };

SONORA_EXPORT bool ModuleEntry (void*)      { return true; }
SONORA_EXPORT void* GetPluginFactory()      { return nullptr; }
SONORA_EXPORT int getThreadsFinished()      { return threadsFinished; }

SONORA_EXPORT bool ModuleExit()
{
    std::thread ([]
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (200));
        ++threadsFinished;
    }).detach();

    return true;
}
