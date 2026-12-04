#include "SWF/Extractor.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    bool ReadFileBytes(const fs::path& a_path, std::vector<uint8_t>& a_out)
    {
        std::ifstream in(a_path, std::ios::binary | std::ios::ate);
        if (!in) {
            return false;
        }
        const auto sz = in.tellg();
        if (sz <= 0) {
            return false;
        }
        a_out.resize(static_cast<std::size_t>(sz));
        in.seekg(0, std::ios::beg);
        return static_cast<bool>(in.read(reinterpret_cast<char*>(a_out.data()), sz));
    }
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "Usage: swf_cli [--out-dir <dir>] <swf_path> [<swf_path>...]\n";
        return 2;
    }

    fs::path outDir;
    std::vector<fs::path> inputs;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--out-dir" && i + 1 < argc) {
            outDir = argv[++i];
        } else {
            inputs.emplace_back(arg);
        }
    }

    if (!outDir.empty()) {
        std::error_code ec;
        fs::create_directories(outDir, ec);
    }

    std::size_t okCount = 0;
    std::size_t failCount = 0;
    std::size_t totalJsonBytes = 0;
    double totalMs = 0.0;

    for (const auto& swfPath : inputs) {
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(swfPath, bytes)) {
            std::cerr << "FAIL [read] " << swfPath.string() << "\n";
            ++failCount;
            continue;
        }

        const auto t0 = std::chrono::high_resolution_clock::now();
        std::string err;
        auto extracted = MAP76::SWF::Extractor::Extract(bytes, &err);
        const auto t1 = std::chrono::high_resolution_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        totalMs += ms;

        if (!extracted) {
            std::cout << "FAIL " << swfPath.filename().string() << " (" << ms << " ms): " << err << "\n";
            ++failCount;
            continue;
        }

        nlohmann::json j = *extracted;
        const std::string dumped = j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        totalJsonBytes += dumped.size();

        if (!outDir.empty()) {
            fs::path outFile = outDir / (swfPath.stem().string() + ".json");
            std::ofstream out(outFile, std::ios::binary);
            out << dumped;
        }

        std::size_t totalOps = 0;
        for (const auto& [cid, shape] : extracted->shapes) {
            totalOps += shape.ops.size();
        }
        std::cout << "OK   " << swfPath.filename().string()
                  << " | " << extracted->width << "x" << extracted->height
                  << " | fps=" << extracted->fps
                  << " | frames=" << extracted->frameCount
                  << " | shapes=" << extracted->shapes.size()
                  << " | ops=" << totalOps
                  << " | sprites=" << extracted->sprites.size()
                  << " | json=" << dumped.size() << " B"
                  << " | " << ms << " ms\n";
        ++okCount;
    }

    std::cout << "\nSummary: ok=" << okCount << " fail=" << failCount
              << " totalJson=" << totalJsonBytes << " B totalTime=" << totalMs << " ms\n";
    return failCount == 0 ? 0 : 1;
}
