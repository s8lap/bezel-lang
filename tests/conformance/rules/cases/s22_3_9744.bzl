//! case: s22_3_9744
//! doc: spec
//! section: 22.3
//! title: an exception from a forwarded ref callee leaves the element unwritten; normal returns write back
//! rule: and on an exception exit no write-back occurs, composing with the copy-out rule above
//! cites: 22.3, 28.9
//! expect: run
//! output: 202
//!   100
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r26_fwd_throw). Fwd forwards its ref
//!   slot to Bump twice; the second Bump throws when boom is true, which is on even i. A normal
//!   return (odd i) writes back the slot's final value, "qr" appended: 100 odd calls give 2 + 200 =
//!   202. An exception exit writes nothing back (100 even calls caught), so the element is untouched
//!   by them. If the exception exit wrote back, the element would grow on every call (402).
module Conf;

public class Program
  public static method Bump(ref s: string, t: string, boom: bool)
    s := s + t;
    if boom then
      throw new Exception("x");
    end if;
  end Bump;

  public static method Fwd(ref s: string, boom: bool)
    Bump(ref s, "q", false);
    Bump(ref s, "r", boom);
  end Fwd;

  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    var n := 0;
    for var i in 0 ..< 200 do
      try
        Fwd(ref xs[0], (i / 2) * 2 = i);
      catch
        Exception => do n := n + 1; end,
      end try;
    end for;
    Console.WriteLine(xs[0].Length);
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
