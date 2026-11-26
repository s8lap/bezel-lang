//! case: s31_4_9941
//! doc: spec
//! section: 31.4
//! title: an empty Message contributes nothing but the qualified type name still appears
//! rule: the qualified type name appears in every rendering, so a rendering is never less informative than the default it replaces
//! cites: 31.4
//! expect: run
//! output: 1
//! notes: Harvested from the F2 #3302 review (r43-rev-c90-f2-impl, ts1_basic and r43-c85 run_tostring_empty_message).
//!   Message is empty, so only the type name is rendered; the type name must still be there (second
//!   requirement of the arrangement sentence). Prints 1 when the rendering contains "Conf.MyErr".
module Conf;

public class MyErr: Exception
  public constructor(m: string) base(m); end constructor;
end MyErr;

public class Program
  private static method Report(e: Exception)
    Console.WriteLine((if e.ToString().Contains("Conf.MyErr") then "1" else "0"));
  end Report;

  public static method Main()
    try
      throw new MyErr("");
    catch
      var e: Exception => Report(e)
    end try;
  end Main;
end Program;
