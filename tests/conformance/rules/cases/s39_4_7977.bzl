//! case: s39_4_7977
//! doc: spec
//! section: 39.4
//! title: a loop over a user's iterator method on a fresh object is rejected
//! rule: `for var x in new Src().Rows() do` over an iterator method `Rows` is rejected
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11616
module Conf;

public class Src
  public N: int := 2;

  public method Rows(): IEnumerable<int>
    for var i in 1 .. N do
      yield return i;
    end for;
  end Rows;

  destructor
    Console.WriteLine("disposed");
  end destructor;
end Src;

public class Program
  public static method Main()
    for var x in new Src().Rows() do
      Console.WriteLine(x);
    end for;
  end Main;
end Program;
