//! case: s26_4_5707
//! doc: spec
//! section: 26.4
//! title: a chain of three blocks over one generic class passes the receiver's instantiation down every
//!   call
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//!   99999999999
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o3).
module Conf;
import System;
// trace: Box<string>("hello"): F() is "hello" (T := string); G() in block 2 calls this.F() at U := string; Twice() calls this.G(); in block 3, H() calls this.Twice() and H2() calls this.G() at W := string. All four reads print "hello" for the string receiver and 99999999999 for the long receiver.
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
  public property Pv: T => this.v;
end Box;
extension Box<T>
  public method F(): T => this.v;
end;
extension Box<U>
  public method G(): U => this.F();
  public method Twice(): U => this.G();
end;
extension Box<W>
  public method H(): W => this.Twice();
  public method H2(): W => this.G();
end;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    Console.WriteLine(b.H());
    Console.WriteLine(b.H2());
    using var c := new Box<long>(99999999999L);
    Console.WriteLine(c.H());
    Console.WriteLine(c.H2());
    return 0;
  end Main;
end Program;
