//! case: l3_2_9792
//! doc: stdlib
//! section: 3.2
//! title: a ?. GetString call on a nullable Encoding joined by ?? yields the decoded string or the default
//! rule: public abstract method GetString(bytes: Array<byte>): string;
//! cites: 3.2, 28.9
//! expect: run
//! output: 800
//! notes: Harvested from the #9831 review (r43-rev-c251-9831, probe s_coalesce2). LEAK-ONLY: the base
//!   compiler printed the same value and leaked the decoded string, which a corpus run row cannot
//!   see; the row pins the value and guards the +1 producer fix against an over-release (a crash or
//!   wrong length) in this position. Trace: en2 is UTF8, so q is "abc" (3); en is null, so q2 is the
//!   default "d" (1); 4 per iteration, 200 iterations = 800.
module Conf;

public class Box
  public name: string? := null;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    var enc: Encoding := Encoding.UTF8;
    var en: Encoding? := null;
    var en2: Encoding? := Encoding.UTF8;
    var bx := new Box();
    for var i in 0 ..< 200 do
      using var b := enc.GetBytes("abc");
      var q := en2?.GetString(b) ?? "d";
      total := total + q.Length;
      var q2 := en?.GetString(b) ?? "d";
      total := total + q2.Length;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
