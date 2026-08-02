#include "Config.h"

#include <fstream>
#include <sstream>

namespace {

constexpr long long U32_MAX = 4294967296LL;  // 2^32, the documented upper bound

// Pulls one integer out of `ss`. On failure the parameter keeps its default and
// the problem is recorded instead of silently vanishing.
void readInt(std::istringstream& ss, long long& out, const std::string& key,
             std::vector<std::string>& errors) {
    long long v = 0;
    if (ss >> v) {
        out = v;
    } else {
        errors.push_back(key + ": expected an integer value");
    }
}

void readInt(std::istringstream& ss, int& out, const std::string& key,
             std::vector<std::string>& errors) {
    long long v = 0;
    readInt(ss, v, key, errors);
    if (v > 2147483647LL) v = 2147483647LL;
    out = static_cast<int>(v);
}

void checkRange(long long v, long long lo, long long hi, const std::string& key,
                std::vector<std::string>& errors) {
    if (v < lo || v > hi) {
        errors.push_back(key + " = " + std::to_string(v) + " is out of range [" +
                         std::to_string(lo) + ", " + std::to_string(hi) + "]");
    }
}

void checkMemSize(long long v, const std::string& key,
                  std::vector<std::string>& errors) {
    if (!Config::isValidMemSize(v)) {
        errors.push_back(key + " = " + std::to_string(v) +
                         " must be a power of two within [64, 65536]");
    }
}

}  // namespace

bool Config::load(const std::string& filename, std::vector<std::string>& errors) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        errors.push_back("cannot open " + filename);
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) continue;

        std::istringstream ss(line);
        std::string key;
        ss >> key;
        if (key.empty() || key[0] == '#') continue;

        if (key == "num-cpu") {
            readInt(ss, numCpu, key, errors);
        } else if (key == "scheduler") {
            ss >> scheduler;
            // config.txt may quote the value: scheduler "rr"
            if (!scheduler.empty() && scheduler.front() == '"') scheduler = scheduler.substr(1);
            if (!scheduler.empty() && scheduler.back() == '"') scheduler.pop_back();
        } else if (key == "quantum-cycles") {
            readInt(ss, quantumCycles, key, errors);
        } else if (key == "batch-process-freq") {
            readInt(ss, batchProcessFreq, key, errors);
        } else if (key == "min-ins") {
            readInt(ss, minIns, key, errors);
        } else if (key == "max-ins") {
            readInt(ss, maxIns, key, errors);
        } else if (key == "delay-per-exec") {
            readInt(ss, delayPerExec, key, errors);
        } else if (key == "max-overall-mem") {
            readInt(ss, maxOverallMem, key, errors);
        } else if (key == "mem-per-frame") {
            readInt(ss, memPerFrame, key, errors);
        } else if (key == "min-mem-per-proc") {
            readInt(ss, minMemPerProc, key, errors);
        } else if (key == "max-mem-per-proc") {
            readInt(ss, maxMemPerProc, key, errors);
        }
    }
    return errors.empty();
}

bool Config::validate(std::vector<std::string>& errors) const {
    checkRange(numCpu, 1, 128, "num-cpu", errors);

    if (scheduler != "fcfs" && scheduler != "rr") {
        errors.push_back("scheduler = \"" + scheduler + "\" must be \"fcfs\" or \"rr\"");
    }

    checkRange(quantumCycles, 1, U32_MAX, "quantum-cycles", errors);
    checkRange(batchProcessFreq, 1, U32_MAX, "batch-process-freq", errors);
    checkRange(minIns, 1, U32_MAX, "min-ins", errors);
    checkRange(maxIns, 1, U32_MAX, "max-ins", errors);
    checkRange(delayPerExec, 0, U32_MAX, "delay-per-exec", errors);

    if (minIns > maxIns) {
        errors.push_back("min-ins (" + std::to_string(minIns) + ") must not exceed max-ins (" +
                         std::to_string(maxIns) + ")");
    }

    checkMemSize(maxOverallMem, "max-overall-mem", errors);
    checkMemSize(memPerFrame, "mem-per-frame", errors);
    checkMemSize(minMemPerProc, "min-mem-per-proc", errors);
    checkMemSize(maxMemPerProc, "max-mem-per-proc", errors);

    if (isValidMemSize(memPerFrame) && isValidMemSize(maxOverallMem) &&
        memPerFrame > maxOverallMem) {
        errors.push_back("mem-per-frame (" + std::to_string(memPerFrame) +
                         ") must not exceed max-overall-mem (" +
                         std::to_string(maxOverallMem) + ")");
    }

    if (isValidMemSize(minMemPerProc) && isValidMemSize(maxMemPerProc) &&
        minMemPerProc > maxMemPerProc) {
        errors.push_back("min-mem-per-proc (" + std::to_string(minMemPerProc) +
                         ") must not exceed max-mem-per-proc (" +
                         std::to_string(maxMemPerProc) + ")");
    }

    return errors.empty();
}
