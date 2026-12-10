//! case: s14_1_9504
//! doc: spec
//! section: 14.1
//! title: an imported generic record with a nested generic-record component
//!   is constructed
//! rule: An **instantiation** of a generic declaration is the constructed
//!   type or constructed member obtained by substituting type arguments for
//!   its type parameters
//! cites: 14.1, 5.1, 9.1, 2.8.3
//! expect: run
//! stdout: 5
//! issue: 10489
//! notes: Harvested from the r45-m64-xmod-generic-record-comp (s14_1_9003)
//!   review (corpus-candidates).
module Conf;
// trace: The component b: Bx<Bx<int>> mentions no type parameter, so it stays Bx<Bx<int>>, the argument's
//   type. r.b.v.v = 5.

import L;

public class Program
  public static method Main(): int
    var bb: Bx<Bx<int>> := new Bx<Bx<int>>(new Bx<int>(5));
    var r := new Rn<int>(bb);
    Console.WriteLine(r.b.v.v.ToString());
    return 0;
  end Main;
end Program;
