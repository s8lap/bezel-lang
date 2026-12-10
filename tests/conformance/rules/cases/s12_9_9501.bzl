//! case: s12_9_9501
//! doc: spec
//! section: 12.9
//! title: an argument of the wrong generic-record instantiation is rejected
//!   at a record component
//! rule: Type parameters without `out` or `in` are invariant. Classes,
//!   records, and concrete generic types are always invariant
//! cites: 12.9, 5.1, 14.1, 9.1
//! expect: reject
//! diagnostic: has a type that is not implicitly convertible
//! issue: 10489
//! notes: Harvested from the rev-m64 (s5_1_9101) review (corpus-candidates).
module Conf;
// trace: Rp<int, string> has components Bx<int> and Bx<string> (14.1 substitution). The second argument bi is
//   a Bx<int>; records are invariant (12.9, "concrete generic types are always invariant"), so Bx<int> does
//   not convert to Bx<string>: rejected at the second argument.

public record Bx<T>(v: T);
public record Rp<A, B>(x: Bx<A>, y: Bx<B>);

public class Program
  public static method Main(): int
    var bi: Bx<int> := new Bx<int>(5);
    var r := new Rp<int, string>(bi, bi);
    return 0;
  end Main;
end Program;
