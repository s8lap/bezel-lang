//! case: s5_1_9802
//! doc: spec
//! section: 5.1
//! title: a long argument is not implicitly convertible to an ordinary interface member's ulong parameter
//! rule: spec §5.1 (v0.361): the conversions that "are **never implicit**" include "Between signed and unsigned
//!   types of the same or narrower width".
//! cites: 5.1, 11.2
//! expect: reject
//! diagnostic: never implicit
//! issue: 10244
//! notes: The ordinary-interface twin of s5_1_9801 — the control the #10244 review measured on both legs: the
//!   ordinary path refuses the same call identically.
module Conf;
// trace: IFace declares `method WriteUInt(value: ulong);`, and the program calls it through an IFace-typed
// receiver with a `long` argument. §5.1's never-implicit list includes "Between signed and unsigned types of the
// same or narrower width (e.g. `int → uint`, `uint → int`, `short → ushort`)" — `long` and `ulong` are the same
// width, one signed and one unsigned, so no implicit conversion carries the argument to the member's parameter.
// MEASURED on the staging tip (ea8020407): the program is refused, the diagnostic reading "the argument `value` to
// call to `WriteUInt` has a type that is not implicitly convertible to the target type (§5.1): between signed and
// unsigned types of the same or narrower width is never implicit" — byte-identical to the agent-surface row's
// (s5_1_9801). The mutant — the same program with the argument bound as a `ulong` — was measured to compile and
// print `uint` / `done`, so the case discriminates on the compile rc.
public interface IFace
  method WriteUInt(value: ulong);
end IFace;
public class Impl: IFace
  public method WriteUInt(value: ulong) Console.WriteLine("uint"); end WriteUInt;
end Impl;
public class Program
  public static method Main(): int
    var s: IFace := new Impl();
    var l: long := 5;
    s.WriteUInt(l);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
