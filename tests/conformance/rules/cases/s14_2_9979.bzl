//! case: s14_2_9979
//! doc: spec
//! section: 14.2
//! title: the standard library's own serializer is reached through an ISerializer-typed receiver
//! rule: spec §14.2 (v0.361) rule 1 (spec line 2647): "**T is a class** that lists I (or any interface extending I) in
//!   its inheritance clause, that inherits from a class which conforms to I, or that conforms **implicitly** — every
//!   class conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)). Implementation may be
//!   direct (the class declares the matching members), inherited (a base class declares them), or compiler-generated
//!   (the implicit `Dispose`)." — and the standard library declares `public class BinarySerializer: ISerializer`
//!   (stdlib §2.15, v0.361, line 971).
//! cites: 14.2, 5.1, 11.2, 2.14, 2.15
//! expect: run
//! output: done
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p12_stdlib_twin. THE SPEC'S VERDICT: ADMIT.
//!   THE DECIDING SENTENCES: §14.2 rule 1's first arm — a class conforms to I when it "lists I (or any interface
//!   extending I) in its inheritance clause" — read on the standard library's own declaration, `public class
//!   BinarySerializer: ISerializer` (stdlib §2.15), so the standard library's serializer conforms to `ISerializer` and
//!   §5.1's row makes the conversion available at an `ISerializer`-typed receiver. The receiver is typed `ISerializer`,
//!   so the call reaches the standard library's own `WriteString`, which writes into the binary buffer and prints
//!   nothing, and the program then prints `done`. This is the accepting twin of s5_1_9970: the control that must STAY
//!   admitted, so it belongs in the corpus and not in a gtest row. It is admitted on BOTH arms, so it is a row that
//!   guards the fix against over-refusal — it is effective only once it is banked `pass`. The format classes are not
//!   auto-imported (stdlib §2.15), so the program names the module. MEASURED on the base (this tree, 99aad29b1): the
//!   program compiles, runs, and prints `done`. MEASURED on the #10722 fix tip (2dc75a654): the same.
module Conf;
import System.Serialization;
public class Program
  public static method Main(): int
    var s: ISerializer := new BinarySerializer();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
