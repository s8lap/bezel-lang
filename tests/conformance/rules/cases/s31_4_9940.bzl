//! case: s31_4_9940
//! doc: spec
//! section: 31.4
//! title: Exception.ToString renders the qualified type name and a non-empty Message
//! rule: A conforming rendering contains: the receiver's **qualified type name**
//! cites: 31.4, 8.5
//! expect: run
//! output: 1 1 1 1
//! notes: Harvested from the F2 #3302 review (r43-rev-c90-f2-impl, ts1_basic). The arrangement is
//!   implementation-defined, so the case asserts only containment: the module-qualified type name of the
//!   user class (Conf.MyErr, stdlib 2.13), its Message, and, through a base-typed catch, that the derived
//!   type name still appears; the interpolated hole renders the same. Prints 1 for each containment.
module Conf;

public class MyErr: Exception
  public constructor(m: string) base(m); end constructor;
end MyErr;

public class Program
  private static method Flag(b: bool): string => (if b then "1" else "0");

  private static method Report(e: Exception)
    var s := e.ToString();
    var t := $"{e}";
    Console.WriteLine($"{Flag(s.Contains("Conf.MyErr"))} {Flag(s.Contains("mine"))} {Flag(t.Contains("Conf.MyErr"))} {Flag(t.Contains("mine"))}");
  end Report;

  public static method Main()
    try
      throw new MyErr("mine");
    catch
      var e: Exception => Report(e)
    end try;
  end Main;
end Program;
