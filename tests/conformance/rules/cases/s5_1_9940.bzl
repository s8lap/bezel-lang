//! case: s5_1_9940
//! doc: spec
//! section: 5.1
//! title: a TextReader is not implicitly converted to the long element of a collection literal
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 15.4
//! expect: reject
//! diagnostic: implicitly
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20, probe b_stdlib_ref_type_reject_sites, the
//!   collection-literal site; written fresh from 5.1). The elements of `[x]` target Array<long>'s
//!   element type, so each converts to long under 5.1; a TextReader is a class (stdlib 7.4), and no
//!   row converts a class to long. Admitting twin: s5_1_9941.
module Conf;
// trace: the literal [x] is typed against Array<long>, so its element x (a TextReader) must convert to
// trace: long; 5.1 gives no class-to-long conversion, so the literal is rejected at that line
import System.IO;

public class Program
  public static method D(x: TextReader)
    var a: Array<long> := [x];
  end D;

  public static method Main()
  end Main;
end Program;
