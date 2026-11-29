//! case: s9_7_9003
//! doc: spec
//! section: 9.7
//! title: a class constructor rebinding a local alias of its string parameter leaves the
//!   caller string intact
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 9.7
//! expect: run
//! stdout: 890
//! issue: 9821
module Conf;
// trace: C(t) copies s to x then rebinds x := "lit"; the caller's t is unaffected, so t.Length is 1 +
// trace: digits of i and c.S.Length is 1; sum over i = 0..199 is 890

public class C
  public property S: string := "";
  public constructor(s: string)
    var x := s;
    x := "lit";
    S := "k";
  end constructor;
end C;
public class Program
  public static method Main()
    var i := 0;
    var tot := 0;
    while i < 200 do
      var t := "q" + i.ToString();
      using var c := new C(t);
      tot := tot + t.Length + c.S.Length;
      i := i + 1;
    end;
    Console.WriteLine(tot);
  end Main;
end Program;
