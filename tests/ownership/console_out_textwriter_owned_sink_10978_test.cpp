// Issue #10978 (§38.2, §37.3, stdlib §2.1, v0.376) — `Console.Out` and
// `Console.Error` at an owned sink.
//
// §38.2 (v0.376): "`owned` may appear on a parameter or return type to mark
// ownership transfer across method boundaries. When a parameter is `owned`,
// the caller relinquishes ownership ...; when a return type is `owned`, the
// caller receives ownership and is responsible for disposal." §37.3
// (v0.376): "properties and indexers do not carry `owned` ... so its return
// is always a borrow" — a property read is a borrow, and the borrow-receiver
// list names "a getter or other non-`owned` call result"; a borrow stored
// into an owned location "is an error ...: the location's holder would
// dispose a value it does not own".
//
// `Console.Out` and `Console.Error` (stdlib §2.1) are the PROCESS's streams.
// A property read of one is a borrow of the process's stream — the caller
// does not own it — so it is a borrow at an `owned` sink, and the program that
// hands it to an `owned` parameter, an `owned` field or an `owned` return is
// refused.
//
// The `TextWriter` head is deliberately out of
// `common::isBorrowBearingBuiltinClassHead`: a `TextWriter` VALUE has no
// run-time representation (#7792), so the head cannot answer "is a read of it
// a borrow?". The PROPERTY READ is the position that answers it, and that is
// where the fix lands — the global head set is untouched, so a `TextWriter`
// value's own classification stays as it was.
//
// The admitting twins (a `using var` over the stream is a borrow-pin, a plain
// parameter is not an owned sink, and the ordinary `Console.Out.WriteLine`
// call) are handed to the conformance corpus as candidates.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefusedChecked;

namespace {

// §38.2's owned-sink refusal, and the field/return twins of it.
constexpr char kOwnedSink[] =
    "a borrow cannot be passed where an `owned` value is required";
constexpr char kOwnedField[] = "a borrow cannot be stored into an `owned` field";
constexpr char kOwnedReturn[] =
    "a borrow cannot be returned as an `owned` value";

// The sink: an `owned` parameter.
const std::string kSink =
    "public class Sink "
    "  public method Eat(owned w: TextWriter): int "
    "    Console.WriteLine(\"ate\"); "
    "    return 0; "
    "  end Eat; "
    "end Sink; ";

std::string program(const std::string& decls, const std::string& body) {
    return "module M; import System; " + decls +
           "public class Program "
           "  public static method Main(): int "
           "    using var s := new Sink(); " + body +
           "    Console.WriteLine(\"end\"); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// §38.2: the process's stream is a borrow at an owned sink.
BEZEL_TEST(console_out_textwriter_owned_sink_10978,
           a_process_stream_is_a_borrow_at_an_owned_sink_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"the owned parameter sink", program(kSink, "s.Eat(Console.Out);")},
             {"the sibling stream", program(kSink, "s.Eat(Console.Error);")}},
            kOwnedSink),
        "");
}

// The field and return twins of the same sink.
BEZEL_TEST(console_out_textwriter_owned_sink_10978,
           a_process_stream_is_a_borrow_at_an_owned_field_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"the owned field sink",
              program("public class Sink "
                      "  public owned W: TextWriter := Console.Out; "
                      "end Sink; ",
                      "")}},
            kOwnedField),
        "");
}

BEZEL_TEST(console_out_textwriter_owned_sink_10978,
           a_process_stream_is_a_borrow_at_an_owned_return_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"the owned return sink",
              program("public class Sink "
                      "  public method Give(): owned TextWriter => Console.Out; "
                      "end Sink; ",
                      "")}},
            kOwnedReturn),
        "");
}
