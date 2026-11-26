//! case: l2_4_9922
//! doc: stdlib
//! section: 2.4
//! title: member names are case-sensitive: Environment.Newline is not NewLine
//! rule: public static readonly property NewLine: string;
//! cites: 2.4
//! expect: reject
//! diagnostic: newline
//! issue: 9385
module Conf;

public class Program
  public static method Main()
    const v := Environment.Newline;
    Console.WriteLine(v.Length);
  end Main;
end Program;
