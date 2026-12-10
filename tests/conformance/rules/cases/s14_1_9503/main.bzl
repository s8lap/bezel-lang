//! case: s14_1_9503
//! doc: spec
//! section: 14.1
//! title: an imported generic record with a concrete generic-record component
//!   is constructed
//! rule: An **instantiation** of a generic declaration is the constructed
//!   type or constructed member obtained by substituting type arguments for
//!   its type parameters
//! cites: 14.1, 5.1, 9.1, 2.8.3
//! expect: run
//! stdout: 5
//! issue: 10489
//! notes: Harvested from the r45-m64-xmod-generic-record-comp (s14_1_9002)
//!   review (corpus-candidates).
module Conf;
// trace: The component b: Bx<int> mentions no type parameter, so substitution leaves it Bx<int>, the
//   argument's type; construction at Rc<int> from another module is admitted as in one module (2.8.3). r.b.v
//   = 5.

import L;

public class Program
  public static method Main(): int
    var b: Bx<int> := new Bx<int>(5);
    var r := new Rc<int>(b);
    Console.WriteLine(r.b.v.ToString());
    return 0;
  end Main;
end Program;
