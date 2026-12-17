//! case: s8_6_0021
//! doc: spec
//! section: 8.6
//! title: an int passed where an Object formal is expected is boxed and its
//!   box renders the int
//! rule: When a value type is used where `Object` (or an interface
//!   implemented by the value type) is expected, the value is **boxed**: a
//!   heap-allocated wrapper holds the value. ... A boxed receiver's
//!   rendering borrows the box's payload for the call, exactly as an
//!   unboxed receiver's borrows the value
//! cites: 8.6, 8.5
//! expect: run
//! stdout: 5
//! notes: Harvested from rev-m39 (p_local_control), the same-module twin of
//!   the cross-module shape the rejected #10661 touched.
module App;

public class M
  public static method F(x: Object): string
    return x.ToString();
  end F;
end M;

public class Program
  public static method Main(): int
    Console.WriteLine(M.F(5));
    return 0;
  end Main;
end Program;
