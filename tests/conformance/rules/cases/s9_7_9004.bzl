//! case: s9_7_9004
//! doc: spec
//! section: 9.7
//! title: a method that rebinds a local alias of its string parameter leaves the caller
//!   string intact
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 1290
//! issue: 9821
module Conf;
// trace: F(t) copies s to x and rebinds x := "lit" (length 3); the caller reads t afterwards (length 1 +
// trace: digits of i); sum over i = 0..199 is 1290

public class Program
  public static method F(s: string): int
    var x := s;
    x := "lit";
    return x.Length;
  end F;
  public static method Main()
    var i := 0;
    var tot := 0;
    while i < 200 do
      var t := "q" + i.ToString();
      tot := tot + F(t) + t.Length;
      i := i + 1;
    end;
    Console.WriteLine(tot);
  end Main;
end Program;
