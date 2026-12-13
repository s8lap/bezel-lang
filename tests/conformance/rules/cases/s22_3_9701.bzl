//! case: s22_3_9701
//! doc: spec
//! section: 22.3
//! title: the same three ref overloads with the int? one declared FIRST select the same ctor
//! rule: **Exact referent type.** The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3
//! expect: run
//! output: 20
//!   -1
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_3_9702_decl_order_reversed). Declaration-order twin of s22_3_9700: the same three overloads with the `int?` one declared FIRST.
module App; import System;
// trace: Identical trace to s22_3_9700, with the `int?` overload declared first instead of third: §22.3 reads the argument's static type, and §22.6 ranks by exactness, so the declaration order of the three overloads does not decide the call. Only the `ref x: int?` overload is applicable (no implicit conversion is admitted at a `ref` argument), so K := 20 and m becomes null, and `m ?? -1` reads -1.
public class E
  public K: int;
  public constructor(ref x: int?) K := 20; x := null; end constructor;
  public constructor(ref x: string) K := 30; end constructor;
  public constructor(ref x: int) K := 10; x := 77; end constructor;
end E;
public class Program
  public static method Main(): int
    var m: int? := null;
    Console.WriteLine(new E(ref m).K);
    Console.WriteLine(m ?? -1);
    return 0;
  end Main;
end Program;
