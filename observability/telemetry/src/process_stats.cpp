#include "tecflix/telemetry/process_stats.hpp"

#include <sstream>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#elif defined(__linux__)
#include <fstream>
#include <iterator>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace tecflix::telemetry {
namespace {

constexpr double kUnavailableSeconds = -1.0;
constexpr std::int64_t kUnavailableBytes = -1;

#if defined(__APPLE__) || defined(__linux__)
double Seconds(const timeval& time) {
    return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) / 1e6;
}

// CPU de usuario + sistema consumida por este proceso.
double CpuSeconds() {
    rusage usage{};
    return getrusage(RUSAGE_SELF, &usage) == 0
               ? Seconds(usage.ru_utime) + Seconds(usage.ru_stime)
               : kUnavailableSeconds;
}
#endif

#if defined(__APPLE__)
std::int64_t ResidentBytes() {
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    const kern_return_t result = task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                           reinterpret_cast<task_info_t>(&info), &count);
    return result == KERN_SUCCESS ? static_cast<std::int64_t>(info.resident_size)
                                  : kUnavailableBytes;
}
#elif defined(__linux__)
std::int64_t ResidentBytes() {
    std::ifstream file("/proc/self/statm");
    const std::string statm((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    return ResidentBytesFromStatm(statm, sysconf(_SC_PAGESIZE)).value_or(kUnavailableBytes);
}
#endif

}  // namespace

std::optional<std::int64_t> ResidentBytesFromStatm(const std::string& statm, long page_size) {
    std::istringstream fields(statm);
    std::int64_t total_pages = 0;
    std::int64_t resident_pages = 0;
    if (page_size <= 0 || !(fields >> total_pages >> resident_pages) || resident_pages < 0) {
        return std::nullopt;
    }
    return resident_pages * page_size;
}

ProcessStats ReadProcessStats() {
#if defined(__APPLE__) || defined(__linux__)
    return ProcessStats{CpuSeconds(), ResidentBytes()};
#else
    return ProcessStats{kUnavailableSeconds, kUnavailableBytes};
#endif
}

}  // namespace tecflix::telemetry
