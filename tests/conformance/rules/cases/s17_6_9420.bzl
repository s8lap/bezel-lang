//! case: s17_6_9420
//! doc: spec
//! section: 17.6
//! title: an instance property with a setter and a field are written through a receiver (twin of 27.6 rejects)
//! rule: The operand must be an assignable lvalue (a local variable, a parameter, a writable field,
//!   an indexer slot, or a property with a setter
//! cites: 17.6, 22.3, 27.6
//! expect: run
//! output: 4
//!   1
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe o01). The accepting twin of
//!   s27_6_9420 to s27_6_9424: the same write forms through a receiver instance, not a type path.
//!   N starts at 0; += 3 gives 3 and ++ gives 4; Bump(ref b.F) takes F from 0 to 1. Green on
//!   staging (fix #9811).
module Conf;
public class Box
  public property N: int;
  public F: int := 0;
  public constructor() end constructor;
end Box;
public class Program
  public static method Bump(ref x: int)
    x := x + 1;
  end Bump;
  public static method Main(): int
    using var b := new Box();
    b.N += 3;
    b.N++;
    Bump(ref b.F);
    Console.WriteLine(b.N);
    Console.WriteLine(b.F);
    return 0;
  end Main;
end Program;
