//! case: s17_4_5001
//! doc: spec
//! section: 17.4
//! title: the operand of `as` stays owned and may be disposed
//! rule: Type tests and ownership. `is`, `is not`, and `as` are non-destructive on
//!   their operand: each reads the operand and inspects its runtime type without
//!   moving from it, so after `if x is T then … end` — and after `var r := x as
//!   T` — `x` retains whatever ownership state it had before the test, and the
//!   narrowing `is` enables (§12.7) transfers nothing. For `as`, the result is
//!   additionally a borrow of `x` (more precisely, a borrow with the same
//!   source as `x`), regardless of whether `x` is owned or borrowed.
//! cites: 17.4, 12.7, 37.3
//! expect: run
//! output: yes
//!   drop
//!   end
//! notes: the operand keeps its ownership through the cast, so the cast's borrow
//!     may not dispose it but the operand may; r49-11139
//!     corpus-candidates/cand_as_operand_disposed.bzl.
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class Program
  public static method Main(): int
    using var o := new I();
    var p := o as I;
    Console.WriteLine((if p <> null then "yes" else "no"));
    o.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
