//! case: s26_4_5701
//! doc: spec
//! section: 26.4
//! title: an extension method calling another block's method binds that block's parameter, renamed
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//!   5
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe w1).
module Conf;
import System;
// trace: Box<string>("hello"): block 1 binds T := string, block 2 binds U := string. F() reads v at T = string; G(): U calls this.F() at the receiver's instantiation, string. Box<int>(5): G() is 5.
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
end Box;
extension Box<T>
  public method F(): T => this.v;
end;
extension Box<U>
  public method G(): U => this.F();
end;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    Console.WriteLine(b.F());
    Console.WriteLine(b.G());
    using var c := new Box<int>(5);
    Console.WriteLine(c.G());
    return 0;
  end Main;
end Program;
