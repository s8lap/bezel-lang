//! case: s7_5_9967
//! doc: spec
//! section: 7.5
//! title: a null-conditional Message read on a null Exception? receiver yields null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 31.4
//! expect: run
//! output: n
//! issue: 9942
//! notes: The receiver is null, so the chain is null and the coalescing operand supplies "n". Harvested
//!   from the #9942 review (rev-m07m19); the admitting side of the fix that refuses an undeclared
//!   member through `?.`.
module Conf;

public class Program
  static method F(e: Exception?)
    Console.WriteLine(e?.Message ?? "n");
  end F;
  public static method Main()
    F(null);
  end Main;
end Program;
