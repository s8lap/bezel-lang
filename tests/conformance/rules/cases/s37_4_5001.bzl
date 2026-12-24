//! case: s37_4_5001
//! doc: spec
//! section: 37.4
//! title: a `using var` over an owned value in a getter block disposes it
//! rule: `using var` declares a local that is disposed when the enclosing block
//!   ends: … Disposal happens on every exit path: normal completion, `break`,
//!   `return`, or exception (process termination — `Environment.Exit`, §33.3 —
//!   is not an exit path of any block: it unwinds nothing).
//! cites: 37.4, 23.3
//! expect: run
//! output: drop
//!   1
//!   drop
//!   1
//! notes: the getter's own block is the enclosing block, so the owned value is
//!     disposed when the getter returns; r49-11139
//!     corpus-candidates/cand_getter_using_owned.bzl (its own section is
//!     §28.10 in the review's note, which v0.374 moved to §37.4).
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class X
  public property P: int get => do
    using var z: OwningArray<I> := [new I()];
    return z.Count;
  end; end P;
end X;

public class Program
  public static method Main(): int
    using var x := new X();
    Console.WriteLine(x.P);
    Console.WriteLine(x.P);
    return 0;
  end Main;
end Program;
