//! case: s8_3_9923
//! doc: spec
//! section: 8.3
//! title: a base-class method that calls this.Equals dispatches to the derived override
//! rule: On a class the member invoked is the one the call `a.Equals(b)` selects
//! cites: 8.4, 8.3
//! expect: run
//! output: False
//!   True
//!   True
//!   77
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe j_virt). A class's default Equals is
//!   reference equality, so B is False against a fresh B and True against itself; D overrides the Object
//!   slot and the call from the B method reaches it: True, and the hash 77.
module Conf;

public class B
  public method Same(o: B): bool => this.Equals(o);
  public method H(): int => this.GetHashCode();
end B;

public class D : B
  public override method Equals(o: Object?): bool => true;
  public override method GetHashCode(): int => 77;
end D;

public class Program
  public static method Main(): int
    var b := new B();
    var d := new D();
    Console.WriteLine(b.Same(new B()));
    Console.WriteLine(b.Same(b));
    Console.WriteLine(d.Same(new B()));
    Console.WriteLine(d.H());
    return 0;
  end Main;
end Program;
