//! case: l3_2_9793
//! doc: stdlib
//! section: 3.2
//! title: Encoding.GetString called inside a lambda over a captured byte array decodes the bytes
//! rule: public abstract method GetString(bytes: Array<byte>): string;
//! cites: 3.2, 28.9
//! expect: run
//! output: 600
//! notes: Harvested from the #9831 review (r43-rev-c251-9831, probe s_lam). LEAK-ONLY: the base compiler
//!   printed the same value and leaked the decoded string, which a corpus run row cannot see; the row
//!   pins the value and guards the +1 producer fix against an over-release (a crash or wrong length)
//!   in this position. Trace: The lambda decodes the captured bytes of "abc": length 3; 200
//!   iterations = 600.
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
      var lam := lambda() => enc.GetString(b);
      total := total + lam().Length;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
