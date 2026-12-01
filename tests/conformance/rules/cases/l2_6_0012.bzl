//! case: l2_6_0012
//! doc: stdlib
//! section: 2.6
//! title: Guid.NewGuid stamps the version-4 and RFC variant bits on every value
//! rule: a version-4 (random) UUID — the version and variant bits are
//!   fixed (0100 / 10), the remaining 122 bits drawn from the runtime's
//!   entropy source
//! cites: 2.6, 2.18
//! expect: run
//! output: version-4 100 variant-10 100
//! issue: 2348
module Conf;

public class Program
  public static method Main()
    var v4 := 0;
    var var10 := 0;
    for var i in 0..99 do
      var s := Guid.NewGuid().ToString();
      if s[14] = '4' then
        v4 := v4 + 1;
      end if;
      if s[19] = '8' or s[19] = '9' or s[19] = 'a' or s[19] = 'b' then
        var10 := var10 + 1;
      end if;
    end for;
    Console.WriteLine($"version-4 {v4} variant-10 {var10}");
  end Main;
end Program;
