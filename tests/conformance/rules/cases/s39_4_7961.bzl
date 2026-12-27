//! case: s39_4_7961
//! doc: spec
//! section: 39.4
//! title: a method may return a query over a fresh array of strings
//! rule: A result whose elements are of a class or interface type that is not runtime-managed
//! cites: 39.4, 37.6
//! expect: run
//! output: x
//!   yy
//! issue: 11616
module Conf;

public class Program
  static method Words(line: string): IEnumerable<string> => line.Split(' ').Where(lambda(s) => s.Length > 0);

  public static method Main()
    for var w in Words("x  yy") do
      Console.WriteLine(w);
    end for;
  end Main;
end Program;
