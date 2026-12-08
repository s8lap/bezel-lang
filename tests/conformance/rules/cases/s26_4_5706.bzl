//! case: s26_4_5706
//! doc: spec
//! section: 26.4
//! title: a method of a generic class calling an extension method binds the block parameter to its own
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//!   99999999999
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o2, the stored-borrow field replaced by
//!   a parameter).
module Conf;
import System;
// trace: Run's parameter b: Box<X> binds the block's T := X, the class's own parameter; W<string> returns "hello", W<long> 99999999999, through the field read F() and the property read FP().
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
  public property Pv: T => this.v;
end Box;
extension Box<T>
  public method F(): T => this.v;
  public method FP(): T => this.Pv;
end;
class W<X>
  public constructor() end constructor;
  public method Run(b: Box<X>): X => b.F();
  public method RunP(b: Box<X>): X => b.FP();
end W;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    using var w := new W<string>();
    Console.WriteLine(w.Run(b));
    Console.WriteLine(w.RunP(b));
    using var c := new Box<long>(99999999999L);
    using var w2 := new W<long>();
    Console.WriteLine(w2.Run(c));
    Console.WriteLine(w2.RunP(c));
    return 0;
  end Main;
end Program;
