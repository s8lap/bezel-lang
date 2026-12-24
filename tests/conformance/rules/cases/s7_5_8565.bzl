//! case: s7_5_8565
//! doc: spec
//! section: 7.5
//! title: the null-conditional read of the same property is admitted
//! rule: `x?.M`
//!   returns null if `x` is null; otherwise it performs the access. The chain
//!   is the whole postfix sequence (grammar A.7's `PrimaryExpr`), its plain
//!   `.`, `[ ]` and `( )` suffixes included, and a suffix to the right of a
//!   `?.` is typed at the value it meets on the path where it runs — the
//!   preceding segment's own declared type, never the nullable type the `?.`
//!   gives the chain's result: `s?.Length.ToString()` over `s: string?` calls
//!   `ToString()` on an `int`, and the chain is a `string?` (#6070).
//! cites: 7.5, 26.5
//! expect: run
//! stdout: True
//! issue: 8564
//! notes: The
//!   accepting twin of s7_5_8564: the smallest legal edit of that program is
//!   dropping the call parentheses, and the read spelling is admitted and
//!   answers non-null. (The twin of the issue's own program, #8564.) The
//!   chain sentence above carries the plain `.` suffix, so `tcs?.Task`
//!   resolves the property exactly as `tcs.Task` does and the read is
//!   admitted. `import System.Threading;` is required to name
//!   `TaskCompletionSource` (§2.3's note), so it is here.

module Conf;

import System.Threading;

public class Program
  public static method Main(): int
    using var tcs := new TaskCompletionSource<int>();
    Console.WriteLine((tcs?.Task <> null).ToString());
    return 0;
  end Main;
end Program;
