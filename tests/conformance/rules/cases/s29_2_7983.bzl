//! case: s29_2_7983
//! doc: spec
//! section: 29.2
//! title: the element type of a literal source is the type that the other elements convert into
//! rule: That is the type of one element into which every other element converts implicitly
//! cites: 29.2, 20
//! expect: run
//! output: long
//!   long
//! issue: 11636
module Conf;

public class Program
  static method Name(x: int): string => "int";
  static method Name(x: long): string => "long";

  public static method Main()
    for var x in [1, 2L] do
      Console.WriteLine(Name(x));
    end;
  end Main;
end Program;
