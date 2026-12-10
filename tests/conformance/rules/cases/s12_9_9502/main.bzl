//! case: s12_9_9502
//! doc: spec
//! section: 12.9
//! title: an imported generic record with a generic-record component rejects
//!   the wrong instantiation
//! rule: Type parameters without `out` or `in` are invariant. Classes,
//!   records, and concrete generic types are always invariant
//! cites: 12.9, 5.1, 14.1, 9.1, 2.8.3
//! expect: reject
//! diagnostic: has a type that is not implicitly convertible
//! issue: 10489
//! notes: Harvested from the r45-m64-xmod-generic-record-comp (s5_1_9001)
//!   review (corpus-candidates).
module Conf;
// trace: At Rw<int> the component is Bx<int>; the argument b is Bx<long>. Records are invariant (12.9), so
//   Bx<long> does not convert to Bx<int>: rejected at the argument. The accepting twin is the cross-module
//   construction at the matching instantiation (s14_1_9503).

import L;

public class Program
  public static method Main(): int
    var b: Bx<long> := new Bx<long>(5);
    var r := new Rw<int>(b);
    return 0;
  end Main;
end Program;
