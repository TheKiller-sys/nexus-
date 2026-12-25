#include "bench_harness.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>

namespace nexus::bench {

void record(RecognitionMetrics& m, Outcome o) {
    switch (o) {
        case Outcome::TruePositive: ++m.truePositives; break;
        case Outcome::TrueNegative: ++m.trueNegatives; break;
        case Outcome::FalsePositive: ++m.falsePositives; break;
        case Outcome::FalseNegative: ++m.falseNegatives; break;
        case Outcome::Abstained: ++m.abstained; break;
    }
}

bool write_report(const std::string& path, const std::string& json) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << json;
    return static_cast<bool>(out);
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    std::ostringstream esc;
                    esc << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(static_cast<unsigned char>(c));
                    out += esc.str();
                } else {
                    out += c;
                }
        }
    }
    return out;
}

std::string json_number(double v, int decimals) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(decimals) << v;
    return ss.str();
}

}  // namespace nexus::bench
