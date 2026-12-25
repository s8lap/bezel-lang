//! case: s22_3_7022
//! doc: spec
//! section: 22.3
//! title: a `ref` argument of the referent type is admitted at a function value
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3
//! expect: run
//! output: 8\n8
//! notes: The accepting twin of s22_3_7021: the same function value, called
//!   with a `ref` argument whose type is exactly the referent type. The
//!   callee's write through the alias is visible in the caller.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: long) => do x := x + 1L; return x; end;
    var a: long := 7;
    Console.WriteLine(g(ref a).ToString());
    Console.WriteLine(a.ToString());
    return 0;
  end Main;
end Program;
