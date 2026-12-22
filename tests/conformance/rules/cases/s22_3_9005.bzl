//! case: s22_3_9005
//! doc: spec
//! section: 22.3
//! title: a function-valued field with a ref parameter cannot be called without ref
//! rule: The caller writes `ref` at the call site.
//! cites: 22.3, 27.1
//! expect: reject
//! diagnostic: ref
//! issue: 9984
//! notes: Harvested from the rv-9984 review (probe c01).
module Conf;
public class H
  public F: (ref int) -> int := lambda(ref x: int) => x;
end H;
public class Program
  public static method Main(): int
    using var h := new H();
    Console.WriteLine(h.F(1));
    return 0;
  end Main;
end Program;
