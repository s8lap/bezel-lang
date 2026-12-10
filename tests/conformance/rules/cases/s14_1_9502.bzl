//! case: s14_1_9502
//! doc: spec
//! section: 14.1
//! title: a generic record with a generic-record component is constructed at
//!   the instantiation
//! rule: An **instantiation** of a generic declaration is the constructed
//!   type or constructed member obtained by substituting type arguments for
//!   its type parameters
//! cites: 14.1, 5.1, 9.1
//! expect: run
//! stdout: 12
//! issue: 10489
//! notes: Harvested from the r45-m64-xmod-generic-record-comp (s14_1_9001)
//!   review (corpus-candidates).
module Conf;
// trace: At Rw<int> the component b: Bx<T> has the type Bx<int>, the argument's type. r.Get() = 7 and r.b.v =
//   5, so 7 + 5 = 12.

public record Bx<T>(v: T);

public record Rw<T>(b: Bx<T>)
  public method Get(): int
    return 7;
  end Get;
end Rw;

public class Program
  public static method Main(): int
    var b: Bx<int> := new Bx<int>(5);
    var r := new Rw<int>(b);
    Console.WriteLine((r.Get() + r.b.v).ToString());
    return 0;
  end Main;
end Program;
