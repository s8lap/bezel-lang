//! case: s12_7_6601
//! doc: spec
//! section: 12.7
//! title: a value a generic choice left in an Object-typed location is an instance of its instantiation
//! rule: `is T` tests whether a value is an instance of `T` and
//!   produces `bool`. ... When a value type is used where `Object`
//!   (or an interface implemented by the value type) is expected,
//!   the value is boxed: a heap-allocated wrapper holds the value.
//! cites: 12.7, 8.6, 37.8
//! expect: run
//! stdout: yes
//! issue: 6478
//! notes: divergence: the compiler accepts the program with zero diagnostics and the program then faults in it; the generic choice is not boxed at the Object-typed field, so the test reads a value that is not there (#6478, the missing boxing feature #3905). The local-variable form of the same test draws the compiler's own `internal:` notes (the type test is DROPPED and reads as false -- #2775), which the residual ratchet counts, so this row routes the value through a field
module Conf;
// trace: The choice G<int>.A(9) is boxed where the Object-typed field h.O is expected, so o holds that box; the test asks whether the value is an instance of G<int>, which it is, so the program prints yes.

public choice G<T>
  A(X: T),
  None;
end G;

public class Holder
  public O: Object;
  public constructor(o: Object) O := o; end constructor;
end Holder;

public class Program
  public static method Main()
    var c := G<int>.A(9);
    using var h := new Holder(c);
    var o := h.O;
    if o is G<int> then
      Console.WriteLine("yes");
    else
      Console.WriteLine("no");
    end if;
  end Main;
end Program;
