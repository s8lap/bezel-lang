//! case: s2_7_6104
//! doc: spec
//! section: 2.7
//! title: a local named like a module prefix outranks the module reading
//! rule: **Resolve the leftmost segment `A` as a bare name**: local scope, then the enclosing
//!   type's accessible members
//! cites: 2.7
//! expect: run
//! stdout: 42
//! notes: Control for #10638: the local A is read as a local, never rejected as an unresolved
//!   module prefix.
module App;
import A.B;
public class Program
  public static method Main()
    var A := 41;
    Console.WriteLine(A + 1);
  end Main;
end Program;
