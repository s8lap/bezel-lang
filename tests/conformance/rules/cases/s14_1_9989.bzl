//! case: s14_1_9989
//! doc: spec
//! section: 14.1
//! title: six clause subclasses of one generic base store each their own type argument
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10
//! expect: run
//! output: a 1 200 2.5 5000000000 z g 6
//! issue: 3524
//! notes: Trace: each subclass passes its argument to B<T>; the six t fields are 1. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public record Rc(W: string, H: long);
public enum Col Red, Green; end Col;
public class B<T>
  public pad: byte := 1; public it: T; public t: int := 1;
  public constructor(v: T) it := v; end constructor;
end B;
public class DS(v: string): B<string>(v) end DS;
public class DY(v: byte): B<byte>(v) end DY;
public class DD(v: double): B<double>(v) end DD;
public class DR(v: Rc): B<Rc>(v) end DR;
public class DE(v: Col): B<Col>(v) end DE;
public class DX: B<string>
  public constructor(v: string) base(v); end constructor;
end DX;
public class Program
  public static method Main(): int
    using var a := new DS("a"); using var b := new DY(byte(200)); using var c := new DD(2.5);
    using var d := new DR(new Rc("z", 5000000000L)); using var e := new DE(Col.Green); using var f := new DX("q");
    Console.WriteLine($"{a.it} {a.t} {b.it} {c.it} {d.it.H} {d.it.W} {(if e.it = Col.Green then "g" else "r")} {a.t + b.t + c.t + d.t + e.t + f.t}");
    return 0;
  end Main;
end Program;
