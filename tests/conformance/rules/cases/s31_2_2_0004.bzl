//! case: s31_2_2_0004
//! doc: spec
//! section: 31.2.2
//! title: a catch arm single-statement body without its terminating semicolon is rejected
//! rule: ends with the statement's `;`
//! cites: 31.2.2, 19.2
//! expect: reject
//! diagnostic: expected ';' after the arm-body statement
//! issue: 9958
//! notes: Harvested by R44 h09 from the m47c review probe; verdict traced from the cited sentence.
module Conf;
// trace: The catch arm body `=> return` is the single-statement form, which ends with the statement's `;`; the `;` is missing before `finally`. IOException is a built-in exception type (§31.4).

public class Program
  private static method F()
    try
      Console.WriteLine("x");
    catch IOException => return
    finally
      Console.WriteLine("y");
    end;
  end F;
  public static method Main()
    F();
  end Main;
end Program;
