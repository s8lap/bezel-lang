//! case: s5_1_9937
//! doc: spec
//! section: 5.1
//! title: a Stream does not implicitly convert to an int local
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1
//! expect: reject
//! diagnostic: implicitly
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20, probe c_builtin_type_reject_stream; written
//!   fresh from 5.1). Stream is an abstract standard-library class (stdlib 7.1); 5.1 gives no
//!   class-to-int conversion, so the initializer is rejected. Before the fix this program aborted
//!   the compiler in the IR verifier. Admitting twin: s5_1_9941.
module Conf;
// trace: x is a Stream, a class; `var n: int := x` needs Stream -> int, which no row of 5.1 gives,
// trace: so the declaration is rejected at that line
import System.IO;

public class Program
  public static method F(x: Stream): int
    var n: int := x;
    return n;
  end F;

  public static method Main()
  end Main;
end Program;
