//! case: s26_4_5711
//! doc: spec
//! section: 26.4
//! title: a block over a subclass of a generic base reads the inherited member at the subclass's types
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5, 12.1
//! expect: run
//! output: hello
//!   hello
//!   99999999999
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o10).
module Conf;
import System;
// trace: Sub<A> : Box<A>, so Sub<string> reaches Box<string>; block 2 `Sub<U>` binds U := string, G(): U calls Box's block method F() (T := string) and H(): U reads the inherited field v. Both print "hello"; for Sub<long> both print 99999999999.
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
end Box;
class Sub<A>: Box<A>
  public constructor(x: A) base(x); end;
end Sub;
extension Box<T>
  public method F(): T => this.v;
end;
extension Sub<U>
  public method G(): U => this.F();
  public method H(): U => this.v;
end;
public class Program
  public static method Main(): int
    using var s := new Sub<string>("hello");
    Console.WriteLine(s.G());
    Console.WriteLine(s.H());
    using var t := new Sub<long>(99999999999L);
    Console.WriteLine(t.G());
    Console.WriteLine(t.H());
    return 0;
  end Main;
end Program;
