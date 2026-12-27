//! case: s39_4_7978
//! doc: spec
//! section: 39.4
//! title: a method may return an enumerator of a fresh array of numbers
//! rule: take over an unbound owned temporary that is their receiver
//! cites: 39.4, 29.1
//! expect: run
//! output: 7
//!   7
//! issue: 11616
module Conf;

public class Program
  static method Numbers(): owned IEnumerator<int>
    return new Array<int>(2, 7).GetEnumerator();
  end Numbers;

  public static method Main()
    using var e := Numbers();
    while e.MoveNext() do
      Console.WriteLine(e.Current);
    end;
  end Main;
end Program;
