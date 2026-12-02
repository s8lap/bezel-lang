//! case: s14_2_9955
//! doc: spec
//! section: 14.2
//! title: out-parameter overloads from two bounds are selected by the out argument's type
//! rule: T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! output: filled!
//!   7
//! issue: 10062
//! notes: Harvested by R44 h09 from the c30a review probe; verdict traced from the cited sentence.
module Conf;
// trace: T: IA, IB. e.Fill(out s) with a string local: only IB.Fill(out string) accepts a string out argument, so R.Fill(out s) stores "filled" + tag = "filled!". e.Fill(out n) with an int local selects IA.Fill(out int): R sets 7. Output filled!, 7.

public interface IA
  method Fill(out x: int);
end IA;
public interface IB
  method Fill(out s: string);
end IB;
public record R(tag: string): IA, IB
  public method Fill(out x: int)
    x := 7;
  end Fill;
  public method Fill(out s: string)
    s := "filled" + tag;
  end Fill;
end R;
public class Prog
  static method DB<T>(e: T): string where T: IA, IB
    var s: string;
    e.Fill(out s);
    return s;
  end DB;
  static method DA<T>(e: T): int where T: IA, IB
    var n: int;
    e.Fill(out n);
    return n;
  end DA;
  public static method Main(): int
    var r := new R("!");
    Console.WriteLine(DB<R>(r));
    Console.WriteLine(DA<R>(r));
    return 0;
  end Main;
end Prog;
