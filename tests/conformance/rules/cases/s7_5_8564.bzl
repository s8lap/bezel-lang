//! case: s7_5_8564
//! doc: spec
//! section: 7.5
//! title: the null-conditional call spelling of a property is refused like the plain spelling
//! rule: `x?.M`
//!   returns null if `x` is null; otherwise it performs the access. The chain
//!   is the whole postfix sequence (grammar A.7's `PrimaryExpr`), its plain
//!   `.`, `[ ]` and `( )` suffixes included, and a suffix to the right of a
//!   `?.` is typed at the value it meets on the path where it runs — the
//!   preceding segment's own declared type, never the nullable type the `?.`
//!   gives the chain's result: `s?.Length.ToString()` over `s: string?` calls
//!   `ToString()` on an `int`, and the chain is a `string?` (#6070).
//! cites: 7.5, 26.5, 27.7
//! expect: reject
//! diagnostic: property
//! issue: 8564
//! notes: The
//!   issue's own program (#8564): the plain `.` spelling is refused with
//!   "`Task` is a property of `TaskCompletionSource`, not a method", and the
//!   `?.` spelling must refuse it the same way — it used to compile, emitting
//!   only the internal #2434 warning and handing back a zero-initialised
//!   slot. The chain sentence above carries the `( )` suffix, so
//!   `tcs?.Task()` resolves `Task` exactly as `tcs.Task()` does: §26.5 rule 1
//!   commits the lookup to the instance member, and §27.7 admits only a
//!   function-typed value to a call, so a property is refused at both
//!   spellings. The accepting twin is s7_5_8565 (the same read without the
//!   call parentheses). `import System.Threading;` is required to name
//!   `TaskCompletionSource` (§2.3's note), so it is here; without it the case
//!   would have a second error ground.

module Conf;

import System.Threading;

public class Program
  public static method Main(): int
    using var tcs := new TaskCompletionSource<int>();
    var x := tcs?.Task();
    return 0;
  end Main;
end Program;
