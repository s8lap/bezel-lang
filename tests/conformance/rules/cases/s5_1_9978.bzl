//! case: s5_1_9978
//! doc: spec
//! section: 5.1
//! title: an int is not implicitly convertible to ISerializer: no primitive declaration lists it
//! rule: §5.1 (spec line 743) "primitives by the compiler-provided conformances ([§11.8](#sec-static-interface-members)),
//!   boxing" — and §14.2 rule 5 (spec line 2651) "**T is a primitive.** A primitive conforms to the interfaces its
//!   standard-library declaration lists: the keyword and PascalCase forms name one type
//!   ([§3.4](#sec-keyword-aliases-for-built-in-types)), and stdlib §9 declares that type in record syntax, so `int`
//!   conforms to `IComparable<int>`/`IEquatable<int>` through the `Int32` declaration exactly as clause 2 reads for
//!   records. A primitive additionally carries the **compiler-provided conformances** of
//!   [§11.8](#sec-static-interface-members): the numeric tower conforms to the stdlib §2.19
//!   `INumber<T>`/`ISteppable<T>`/`IParsable<T>` interfaces, and `char` to `ISteppable<char>`/`IParsable<char>`, with no
//!   declaration listing them — the intrinsic operations serve as the member witnesses."
//! cites: 5.1, 14.2, 11.8, 2.14, 2.19, 9
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10722
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p22_int_source. THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: §5.1's reference-conversion row reaches a primitive only by the conformances the compiler
//!   provides for it, and §14.2 rule 5 says a primitive conforms exactly to the interfaces its own standard-library
//!   declaration lists — `int` is `IComparable<int>`/`IEquatable<int>` through stdlib §9's `Int32` declaration, plus
//!   the numeric tower's `INumber<int>`/`ISteppable<int>`/`IParsable<int>` — and none of them is `ISerializer`, so the
//!   conversion does not exist. The SOURCE is an `int` literal, which is what rule 5 decides; the producer's draft of
//!   this row bound a string instead, and a string is a reference type and not a primitive (§3.1's type kinds), so
//!   rule 5 would not have decided that program.
//!   MEASURED on the base (this tree, 99aad29b1): the program COMPILES (rc=0), runs to exit 0 and prints `done` — the
//!   compiler admits what the spec refuses. The program makes no call through `s`, and that is deliberate: with a call
//!   the base does not merely admit the program, it fails its own codegen ("Load operand must be a pointer"), which
//!   would make this row green on the base and pin nothing.
//!   MEASURED on the #10722 fix tip (2dc75a654): REFUSED (rc=1) with "the initializer for `s` has a type that is not
//!   implicitly convertible to the target type (§5.1): a primitive conforms to the interfaces its own standard-library
//!   declaration lists (§14.2 rule 5, stdlib §9), and none of them lists `ISerializer`". Banked `fail` against #10722,
//!   turning `pass` when the fix lands.
module Conf;
public class Program
  public static method Main(): int
    var s: ISerializer := 5;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
