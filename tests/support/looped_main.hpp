// looped_main.hpp — wrap a one-shot `Main(): int` test program in a 200-pass
// loop, so a per-call leak or use-after-free is multiplied past any one-shot
// noise floor (CLAUDE.md *Vacuous-oracle traps*: one-shot leak repros).
//
// The program's `method Main(): int` is renamed `Once` and a new `Main` calls it
// `passes` times, returning the LAST pass's result (an exit code, so it stays
// within 0..255 when `Once` does). A source without exactly one
// `method Main(): int` and one `end Main;` is returned EMPTY, which fails to
// compile — so a mismatch turns the row red rather than silently testing the
// unlooped program.
//
// First used by fix #7170 / #7215 (§28.3 *Calls mint* clause 7, K1.6, stdlib §5,
// §28.9, v0.361): the admitted string-minting selectors pool their results in
// the runtime, and the row must show that pooling reclaims every pass.
#pragma once

#include <string>

namespace bezel::test {

inline std::string loopedMain(const std::string& src, int passes = 200) {
    const std::string head = "method Main(): int ";
    const std::string tail = "end Main;";
    size_t h = src.find(head);
    size_t t = src.find(tail);
    if (h == std::string::npos || t == std::string::npos ||
        src.find(head, h + 1) != std::string::npos ||
        src.find(tail, t + 1) != std::string::npos || t < h)
        return std::string();
    std::string out = src;
    out.replace(t, tail.size(), "end Once;");
    out.replace(h, head.size(),
                "method Main(): int var r: int := 0; for var k in 1 .. " +
                    std::to_string(passes) +
                    " do r := Once(); end for; return r; end Main; "
                    "public static method Once(): int ");
    return out;
}

}  // namespace bezel::test
