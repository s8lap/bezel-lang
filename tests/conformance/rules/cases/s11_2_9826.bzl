//! case: s11_2_9826
//! doc: spec
//! section: 11.2
//! title: a widened implementation inherited by a derived class receives the caller's value
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1
//! expect: run
//! output: b8
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. The derived
//!   class D lists nothing itself and inherits B's widened implementation (§14.2 rule 1). Trace: q.M(8)
//!   on a D<string> reaches B.M with x = 8 and returns "b8".
module Conf;

public interface I
  method M(x: int): string;
end I;

public class B<U>: I
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return "b" + x!.ToString();
  end M;
end B;

public class D<U>: B<string>
  public constructor() end constructor;
end D;

public class Program
  public static method Main()
    var q: I := new D<string>();
    Console.WriteLine(q.M(8));
  end Main;
end Program;
