//! case: l3_2_9791
//! doc: stdlib
//! section: 3.2
//! title: Encoding.GetString inside an interpolation hole decodes the bytes and the string is usable
//! rule: public abstract method GetString(bytes: Array<byte>): string;
//! cites: 3.2, 28.9
//! expect: run
//! output: 1000
//! notes: Harvested from the #9831 review (r43-rev-c251-9831, probe s_interp). LEAK-ONLY: the base
//!   compiler printed the same value and leaked the decoded string, which a corpus run row cannot
//!   see; the row pins the value and guards the +1 producer fix against an over-release (a crash or
//!   wrong length) in this position. Trace: UTF-8 bytes of "abc" decode to "abc"; the interpolation
//!   is "abc-x", length 5; 200 iterations = 1000.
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
      var t := $"{enc.GetString(b)}-x";
      total := total + t.Length;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
