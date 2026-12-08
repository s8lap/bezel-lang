//! case: s5_1_8801
//! doc: spec
//! section: 5.1
//! title: Math.Min over a type parameter yields T, so no int or string
//!   overload applies
//! rule: inside the generic body a `T`-typed value converts to the bound
//! cites: 5.1, 22.6, 14.2
//! expect: reject
//! diagnostic: converts a type-parameter value only to
//! issue: 10448
//! notes: Harvested from the rev-10448 review (corpus-candidates,
//!   p12_overload_arg).
module Conf;
// trace: Math.Min(a, b) has type T inside Gen. A T-typed value converts to its bound IComparable<T> (and Object), not to int or string (5.1), so neither Take overload is applicable and the call is rejected.

public class Program
  public static method Take(x: int): string => "int";
  public static method Take(x: string): string => "string";
  public static method Gen<T>(a: T, b: T): string where T: IComparable<T>
    return Take(Math.Min(a, b));
  end Gen;
end Program;
