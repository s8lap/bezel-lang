// fix #11151 (§35.4, §9.7, §28.9, §35.12, v0.370): a choice payload whose
// declared type is a RUNTIME-MANAGED reference type (`Type`) is
// classification-neutral — it holds no borrow, because runtime-managed values
// have unbounded lifetime by construction (§9.7) — so the choice is
// value-like (§35.4 rule 3) and sendable (§35.12).
//
// The classifier took every declaration-less built-in for a borrow, so a
// choice that held a `Type` was neither an async result (§30.1) nor a channel
// item (§30.14).
//
// Every row is red on the base. The payloads that DO carry a borrow (a user
// class, an interface, `Object`) are conformance-corpus cases, not rows: they
// are green on the base and pin nothing about this fix.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

void prints(const bezel::test::JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* const kSendable = R"bzl(module M;
import System;
import System.Collections.Generic;
public choice Token
  Type(V: Type), Nothing;
end Token;
public choice MaybeToken
  Type(V: Type?), Nothing;
end MaybeToken;
public choice Boxed<T>
  Type(V: Type), Value(W: T);
end Boxed;
public class S<T> where T: sendable
  public static method Ok(): int => 1;
end S;
public class C
  public static method Main(): int
    var n := S<Token>.Ok() + S<MaybeToken>.Ok() + S<Boxed<int>>.Ok();
    Console.WriteLine(n);
    return 0;
  end Main;
end C;
)bzl";

const char* const kAsyncAndChannel = R"bzl(module M;
import System;
import System.Collections.Generic;
import System.Threading;
public choice Found
  Entry(V: Type), Missing;
end Found;
public class C
  public static async method Find(n: int): Task<Found>
    await Task.Delay(1);
    if n = 0 then return Found.Missing; end if;
    return Found.Missing;
  end Find;
  public static method Show(f: Found)
    case f of
      Entry(var t) => Console.WriteLine("entry"),
      Missing => Console.WriteLine("missing")
    end;
  end Show;
  public static async method Main(): Task<int>
    C.Show(await C.Find(0));
    var f := await C.Find(4);
    using var ch := new Channel<Found>();
    using var tx := ch.NewSender();
    tx.Send(f);
    C.Show(await ch.Receive());
    C.Show(f);
    return 0;
  end Main;
end C;
)bzl";

// The IMPORTED shape of the same choice: the token's name travels in the
// dependency's metadata, not in an AST node, so the two spellings of one
// type must not answer differently (§2.2 / #10115's rule).
const std::string kImportedLib = R"bzl(module Lib;
import System;
public choice Ch
  A(V: Type), B;
end Ch;
)bzl";

const std::string kImportedMain = R"bzl(module M;
import System;
import System.Collections.Generic;
import Lib;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    Console.WriteLine(Chk<Ch>.Ok());
    return 0;
  end Main;
end Program;
)bzl";

}  // namespace

BEZEL_TEST(choice_type_payload_11151,
           a_choice_with_a_type_payload_is_sendable_spec_35_12) {
    prints(runAot(kSendable), "3\n");
}

BEZEL_TEST(choice_type_payload_11151,
           async_result_and_channel_item_spec_30_1_spec_35_4) {
    prints(runAot(kAsyncAndChannel), "missing\nmissing\nmissing\n");
}

BEZEL_TEST(choice_type_payload_11151,
           an_imported_choice_with_a_type_payload_is_sendable_spec_35_12) {
    prints(bezel::test::runAotModules({{"Lib", kImportedLib},
                                       {"M", kImportedMain}},
                                      "M"),
           "7\n");
}
