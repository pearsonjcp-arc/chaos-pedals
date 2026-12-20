#pragma once

#include <array>
#include <cstdlib>
#include <string>

// The six pedals in the plugin and the order they are chained in.
namespace modules
{
    // The numbers are stored in sessions: never renumber, only append.
    enum Module { Gate = 0, Octaver, Overdrive, Fuzz, Chaos, Preamp, Count };

    inline constexpr std::array<const char*, Count> names { "GATE", "OCTAVER", "OVERDRIVE", "FUZZ", "CHAOS", "PREAMP" };

    // chain[i] = which module runs in position i (0 = first, straight after the input gain)
    using Order = std::array<int, Count>;

    inline constexpr Order defaultOrder { Gate, Octaver, Overdrive, Fuzz, Chaos, Preamp };

    inline bool isValid (const Order& o)
    {
        std::array<bool, Count> seen {};
        for (int m : o)
        {
            if (m < 0 || m >= Count || seen[(size_t) m]) return false;
            seen[(size_t) m] = true;
        }
        return true;
    }

    // "0,1,2,3,4,5" <-> Order. parse() returns defaultOrder for anything invalid.
    // Sessions saved before the Preamp existed have five entries: the Preamp is added at the end.
    inline std::string toString (const Order& o)
    {
        std::string s;
        for (size_t i = 0; i < o.size(); ++i) s += (i ? "," : "") + std::to_string (o[i]);
        return s;
    }

    inline Order parse (const std::string& s)
    {
        Order o {};
        size_t n = 0, pos = 0;
        while (pos < s.size() && n < o.size())
        {
            char* end = nullptr;
            const long v = std::strtol (s.c_str() + pos, &end, 10);
            if (end == s.c_str() + pos) return defaultOrder;
            o[n++] = (int) v;
            pos = (size_t) (end - s.c_str());
            if (pos < s.size() && s[pos] == ',') ++pos;
        }
        if (n == o.size() - 1)                       // a five-pedal order from an older version
        {
            o[n] = Preamp;
            return isValid (o) ? o : defaultOrder;
        }

        return (n == o.size() && isValid (o)) ? o : defaultOrder;
    }
}
