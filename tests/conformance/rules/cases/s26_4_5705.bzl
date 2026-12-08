//! case: s26_4_5705
//! doc: spec
//! section: 26.4
//! title: a generic method calling an extension method binds the block parameter to its own type parameter
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//!   hello
//!   5
//!   5
//!   5
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o1).
module Conf;
import System;
// trace: inside Get<X>, the receiver b: Box<X> binds the block's T := X, the method's own parameter; the call is at that instantiation, so Get<string> returns "hello", Get<int> 5 and Get<long> 99999999999. GetH renders the value through an interpolation hole at T := X: "hello", then "5".
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
  public property Pv: T => this.v;
end Box;
extension Box<T>
  public method F(): T => this.v;
  public method FP(): T => this.Pv;
  public method FH(): string => $"{this.v}";
end;
class Util
  public static method Get<X>(b: Box<X>): X => b.F();
  public static method GetP<X>(b: Box<X>): X => b.FP();
  public static method GetH<X>(b: Box<X>): string => b.FH();
end Util;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    Console.WriteLine(Util.Get<string>(b));
    Console.WriteLine(Util.GetP<string>(b));
    Console.WriteLine(Util.GetH<string>(b));
    using var c := new Box<int>(5);
    Console.WriteLine(Util.Get<int>(c));
    Console.WriteLine(Util.GetP<int>(c));
    Console.WriteLine(Util.GetH<int>(c));
    using var d := new Box<long>(99999999999L);
    Console.WriteLine(Util.Get<long>(d));
    return 0;
  end Main;
end Program;
