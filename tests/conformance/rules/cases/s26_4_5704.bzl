//! case: s26_4_5704
//! doc: spec
//! section: 26.4
//! title: an extension method calling another block's property-reading and interpolating methods agrees
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5, 18.5
//! expect: run
//! output: hello
//!   hello
//!   5
//!   5
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe w2).
module Conf;
import System;
// trace: Box<string>("hello"): F() reads the property Pv at T = string, "hello"; F2() interpolates this.v, "hello"; G()/G2() in the second block call them at U := string. Box<int>(5): G() is 5 and G2() is the interpolation of 5, "5".
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
  public property Pv: T => this.v;
end Box;
extension Box<T>
  public method F(): T => this.Pv;
  public method F2(): string => $"{this.v}";
end;
extension Box<U>
  public method G(): U => this.F();
  public method G2(): string => this.F2();
end;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    Console.WriteLine(b.G());
    Console.WriteLine(b.G2());
    using var c := new Box<int>(5);
    Console.WriteLine(c.G());
    Console.WriteLine(c.G2());
    return 0;
  end Main;
end Program;
